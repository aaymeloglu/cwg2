// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane B: the hospital pass
// 004ab480 (re/export/stage40-evidence/pins-interlude.md §2, §5). Hand-built rows per section,
// a scripted Rng, and the rename and promotion predicates against interlude_corpus.py.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/branch_rank.h"
#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/campaign_interlude.h"
#include "rules/campaign_writeback.h"
#include "battle/battle_names.h"
#include "battle/battle_model.h"
#include "rules/leader_replacement.h"
#include "rules_test_util.h"
#include "spread_fixture_text.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

using Pool = std::array<int, 4>;
constexpr Pool kEmptyPool{kNoneId, kNoneId, kNoneId, kNoneId};
using Calls = std::vector<std::pair<int, int>>;

// RANK ids by name (RANK.TXT): index = id - 1001.
constexpr int kLtGen = 1006, kMajGen = 1007, kBrigGen = 1008, kColonel = 1009, kLtCol = 1010, kMajor = 1011,
              kCaptain = 1012;

SpreadTable unitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Branch"};
    t.rows = {{"9001", "5", "1", "1", "1001"}};  // Infantry
    return t;
}

BranchTable shippedBranches() {
    const std::string& text = test::kBranchText;
    return parseBranchTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "BRANCH.TXT");
}
RankTable shippedRanks() {
    const std::string& text = test::kRankText;
    return parseRankTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "RANK.TXT");
}

LeaderRecord leaderRec(int id, std::string name, int rankId, int health = 99) {
    LeaderRecord l;
    l.id = id;
    l.name = std::move(name);
    l.rankId = rankId;
    l.side = 0;
    l.branchId = 1001;
    l.health = health;
    l.u6 = l.u7 = l.u8 = 60;
    return l;
}

OrgRecord orgRec(int id, std::string name, int level, std::array<int, 3> ancestors, int commanderId,
                 Pool pool = kEmptyPool) {
    OrgRecord o;
    o.id = id;
    o.name = std::move(name);
    o.orgLevel = level;
    o.corpsOrgId = ancestors[0];
    o.divisionOrgId = ancestors[1];
    o.brigadeOrgId = ancestors[2];
    o.leaderId = commanderId;
    o.u18 = commanderId;  // f18 repeats f5 in 99.995% of corpus rows
    o.side = 0;
    o.unitTypeId = 9001;
    o.leaderPool = pool;
    return o;
}

UnitRecord unitRec(int id, int orgId, int leaderId, int hexId) {
    UnitRecord u = makeUnit(id, 0, hexId, 0, 9001);
    u.orgNodeId = orgId;
    u.leaderId = leaderId;
    u.weaponId = 501;
    return u;
}

// A Confederate corps 100 -> division 110 -> brigade 120 "Law's Bde" -> regiments 121, 122.
// Units: state 0 in brigade 120, 1 in regiment 121. Org indices: 100 0, 110 1, 120 2, 121 3, 122 4.
struct Army {
    std::vector<UnitRecord> units{unitRec(1, 120, 5120, 101), unitRec(2, 121, 5121, 102)};
    std::vector<LeaderRecord> leaders{
        leaderRec(5100, "James Longstreet", kLtGen), leaderRec(5110, "John Hood", kMajGen),
        leaderRec(5120, "Evander Law", kBrigGen),    leaderRec(5121, "William Oates", kColonel),
        leaderRec(5122, "James Sheffield", kColonel)};
    std::vector<OrgRecord> orgs{orgRec(100, "First Corps", 0, {100, kNoneId, kNoneId}, 5100),
                                orgRec(110, "Hood's Div", 1, {100, 110, kNoneId}, 5110),
                                orgRec(120, "Law's Bde", 2, {100, 110, 120}, 5120),
                                orgRec(121, "15th AL Reg", 3, {100, 110, 120}, 5121),
                                orgRec(122, "48th AL Reg", 3, {100, 110, 120}, 5122)};
    LeaderRecord& leader(int id) {
        for (LeaderRecord& l : leaders)
            if (l.id == id) return l;
        throw std::logic_error("no leader");
    }
    OrgRecord& org(int id) {
        for (OrgRecord& o : orgs)
            if (o.id == id) return o;
        throw std::logic_error("no org");
    }
};

constexpr int kCorps = 0, kDivision = 1, kBrigade = 2, kRegiment = 3, kRegiment2 = 4;

struct Pass {
    ScenarioSet set;
    BattleState st;
    CampaignArmy army;
    InterludeInputs in;
    int leader(int id) const { return set.roster.leaderIndexById(id); }
    LeaderState& L(int id) { return st.leaders[size_t(leader(id))]; }
    InterludeReport run(Rng& rng) { return runHospitalPass(st, army, in, rng); }
};

Pass build(const Army& a, int scenarioLevel = 2) {
    Pass p;
    p.set.roster = resolveRoster(a.units, a.leaders, a.orgs, unitTypes(), makeWeapons());
    p.set.branches = shippedBranches();
    p.set.ranks = shippedRanks();
    p.st = buildBattleState(p.set);
    p.army = CampaignArmy{p.set.roster.orgs, p.set.roster.leaders};
    p.in = InterludeInputs{scenarioLevel, p.set.branches, p.set.ranks, 0, 0};
    return p;
}

const std::string kHealthHeader = "Name\tHealth\tCondition\n\n";
const std::string kPromotionsHeader = "\n\n\n\tPromotions\n\nName\tUnit\tPromoted To\n\n";
const std::string kReplacements = "\n\n\tReplacements\n\n";

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

TEST_CASE("an InterludeReport starts with no text for either side", "[stage40][interlude]") {
    const InterludeReport report;
    CHECK(report.text[0].empty());
    CHECK(report.text[1].empty());
}

// --- 00474170 -----------------------------------------------------------------------------------

TEST_CASE("00474170: the last word of the name, \"'s \" and the BRANCH suffix of the level", "[stage40][interlude]") {
    const BranchTable b = shippedBranches();
    CHECK(genericOrgName("Evander Law", b, 0, 2) == "Law's Bde");
    CHECK(genericOrgName("John Bell Hood", b, 0, 1) == "Hood's Div");
    CHECK(genericOrgName("Stuart", b, 1, 2) == "Stuart's CavBde");  // no space: the whole name
    CHECK(genericOrgName("Bde Leader #0", b, 0, 2) == "#0's Bde");  // a mint (pins-interlude §12.1)
    CHECK(genericOrgName("Evander Law ", b, 0, 2) == "'s Bde");     // a trailing space: an empty word
    CHECK(genericOrgName("Evander Law", b, 0, 4) == "Law's ");      // level outside 0..3
    CHECK(genericOrgName("Evander Law", b, -1, 2) == "Law's ");     // port bound: unresolved branch row
}

// --- §2.2 heal rolls and §2.3 the health table -------------------------------------------------

TEST_CASE("heal (004acc40): rand()%100 - 25 clamped to 0..99, only health 1..98 rolls", "[stage40][interlude]") {
    Army a;
    a.leader(5110).health = 90;  // +74 -> clamped to 99
    a.leader(5120).health = 10;  // -25 -> clamped to 0
    a.leader(5121).health = 0;   // dead: no roll
    a.leader(5122).health = 70;
    Pass p = build(a);
    p.L(5120).outOfAction = p.L(5110).outOfAction = p.L(5122).outOfAction = true;  // already out: no fill
    ScriptedRng rng({99, 0, 30});
    p.run(rng);
    CHECK(rng.calls == Calls{{0, 99}, {0, 99}, {0, 99}});  // 5110, 5120, 5122 in table order
    CHECK(p.L(5110).health == 99);
    CHECK(p.L(5120).health == 0);
    CHECK(p.L(5122).health == 75);
    CHECK(p.L(5100).health == 99);
}

TEST_CASE("the health table (004acac0): every condition string, by health, +0x90 and the heal delta",
          "[stage40][interlude]") {
    struct Row {
        int health;
        bool out, wounded;
        int roll;  // -1: no roll (health 0 or 99)
        std::string expected;
    };
    const std::vector<Row> rows = {
        {0, false, true, -1, "William Oates\t0\tDied in Combat\n"},
        {0, true, true, -1, "William Oates\t0\tDied in Hospital\n"},
        {15, true, false, 25, "William Oates\t15\tRetired From Active Duty\n"},
        {30, true, false, 20, "William Oates\t25\tCritical and Deteriorating\n"},
        {30, true, false, 25, "William Oates\t30\tCritical, but Stable\n"},
        {70, true, false, 24, "William Oates\t69\tSerious and Deteriorating\n"},
        {60, true, false, 30, "William Oates\t65\tSerious but Improving\n"},
        {80, true, false, 30, "William Oates\t85\tGranted Furlough\n"},
        {99, true, false, -1, "William Oates\t99\tFully Recovered\n"},
    };
    for (const Row& r : rows) {
        CAPTURE(r.health, r.out, r.roll);
        Army a;
        a.leader(5121).health = r.health;
        Pass p = build(a);
        p.L(5121).outOfAction = r.out;
        p.L(5121).woundedThisBattle = r.wounded;
        ScriptedRng rng(r.roll < 0 ? std::vector<int>{} : std::vector<int>{r.roll});
        const InterludeReport rep = p.run(rng);
        CHECK(rep.text[0].rfind(kHealthHeader, 0) == 0);
        CHECK(contains(rep.text[0], r.expected));
        CHECK(rep.text[1].empty());
    }
}

TEST_CASE("the health table skips a dead leader not wounded this battle, and lists no row for a healthy one",
          "[stage40][interlude]") {
    Army a;
    a.leader(5121).health = 0;
    Pass p = build(a);
    ScriptedRng rng({});
    const InterludeReport rep = p.run(rng);
    CHECK(rep.text[0] == kHealthHeader);  // the header comes with any living leader; no rows
}

TEST_CASE("heal: below 61 a leader not yet out is newly out, and his org is refilled at once; the mint's "
          "draw follows his roll (pins-interlude §5 item 1)",
          "[stage40][interlude]") {
    Army a;
    a.leader(5121).health = 80;
    a.leader(5122).health = 80;
    Pass p = build(a);
    ScriptedRng rng({0, 7, 50});  // 5121: 80-25=55; the mint's portrait; 5122: 80+25=99
    const InterludeReport rep = p.run(rng);
    CHECK(rng.calls == Calls{{0, 99}, {0, 19}, {0, 99}});
    CHECK(p.L(5121).outOfAction);
    REQUIRE(p.st.leaders.size() == 6);
    CHECK(p.st.orgs[kRegiment].commanderIdx == 5);  // 004ad5b0 on +0x88 = regiment 121: the mint
    CHECK(p.st.orgs[kRegiment].u18LeaderIdx == p.leader(5121));  // f18 held: kept (004ad510)
    // §2.6's 633 (he is out, wounded this battle, 20..98), then §2.8's 638 and 639, each naming the
    // new commander.
    const std::string mint = "Reg Leader #0";
    CHECK(p.st.leaders[5].name == mint);
    CHECK(contains(rep.text[0], kReplacements + "Lieutenant " + mint +
                                    " has temporarily assumed command of the 15th AL Reg due to the hospitalization "
                                    "of Colonel William Oates.\n\n"
                                    "\nColonel William Oates of the 15th AL Reg had to be hospitalized due to the "
                                    "severity of the wounds that he suffered in combat.\n"
                                    "While recovering, the 15th AL Reg will be temporarily led by Lieutenant " +
                                    mint + ".\n\n"));
    CHECK(contains(rep.text[0], "William Oates\t55\tSerious and Deteriorating\n"));
    CHECK(!p.L(5122).outOfAction);
    CHECK(p.L(5122).health == 99);
}

TEST_CASE("A leader kept in command by a 0x67 No (41..60, +0x94 set, +0x90 clear) goes to hospital at the "
          "interlude",
          "[interlude][leader48]") {
    Army a;
    a.leader(5121).health = 50;
    Pass p = build(a);
    p.L(5121).woundedThisBattle = true;  // 462e3f; the No skipped 462e4f and the replacement
    REQUIRE(!p.L(5121).outOfAction);
    REQUIRE(p.st.orgs[kRegiment].commanderIdx == p.leader(5121));
    ScriptedRng rng({25, 7});  // heal +0: 50; the mint's portrait
    const InterludeReport rep = p.run(rng);
    CHECK(rng.calls == Calls{{0, 99}, {0, 19}});
    CHECK(p.L(5121).outOfAction);
    CHECK(p.st.orgs[kRegiment].commanderIdx == 5);  // refilled at once, as for any leader newly out
    CHECK(contains(rep.text[0], "Colonel William Oates of the 15th AL Reg had to be hospitalized"));
    CHECK(contains(rep.text[0], "William Oates\t50\t"));
    CHECK(!p.L(5121).woundedThisBattle);  // 4ac747
}

TEST_CASE("heal: the threshold is health < 61 (4acc9a, 4accba), and +0x94 is set below it even for a leader "
          "already out",
          "[stage40][interlude]") {
    Army a;
    a.leaders.push_back(leaderRec(5201, "John Cussons", kCaptain));
    a.org(121).leaderPool = Pool{5201, kNoneId, kNoneId, kNoneId};  // 121's fill ends in tier 1
    a.leader(5121).health = 85;  // -25 -> 60: out
    a.leader(5122).health = 86;  // -25 -> 61: not out
    a.leader(5120).health = 70;  // already out: -25 -> 45, wounded this battle, no fill
    Pass p = build(a);
    p.L(5120).outOfAction = true;
    const int sheffield = p.leader(5122);
    p.st.orgs[kBrigade].commanderIdx = sheffield;  // Law was replaced in an earlier battle
    ScriptedRng rng({0});
    const InterludeReport rep = p.run(rng);
    CHECK(p.L(5121).outOfAction);
    CHECK(p.st.orgs[kRegiment].commanderIdx == p.leader(5201));
    CHECK(!p.L(5122).outOfAction);
    CHECK(p.st.orgs[kBrigade].commanderIdx == sheffield);  // no refill for one already out
    // +0x94 is read by §2.6 before the cleanup: 633 for Law (out, wounded, 45).
    CHECK(contains(rep.text[0], "Colonel James Sheffield has temporarily assumed command of Law's Bde due to the "
                                "hospitalization of Brigadier Gen Evander Law.\n\n"));
}

TEST_CASE("heal: a pool leader newly out refills the pool's org (+0x88), displacing its commander; tier 1 "
          "can pick him (pins-interlude §11 draft 4, ported as a quirk)",
          "[stage40][interlude]") {
    Army a;
    a.leaders.push_back(leaderRec(5201, "John Cussons", kCaptain, 80));
    a.org(122).leaderPool = Pool{5201, kNoneId, kNoneId, kNoneId};
    Pass p = build(a);
    const int cussons = p.leader(5201);
    REQUIRE(p.L(5201).homeOrgId == 122);
    ScriptedRng rng({0});  // 80 - 25 = 55
    p.run(rng);
    CHECK(p.L(5201).outOfAction);
    // 004ad5b0 on 122: tier 1 (004636b0) has no health or flag test, so the wounded pool leader
    // himself takes the command; Sheffield is displaced (f18 held: kept).
    CHECK(p.st.orgs[kRegiment2].commanderIdx == cussons);
    CHECK(p.st.orgs[kRegiment2].u18LeaderIdx == p.leader(5122));
    CHECK(p.st.orgs[kRegiment2].poolIdx[0] == -1);
}

// --- §2.4 promotions ---------------------------------------------------------------------------

TEST_CASE("promotions (004ac990): one rank toward the BRANCH target, nine rand()%3 gains, the line under the "
          "section header",
          "[stage40][interlude]") {
    Army a;
    a.leader(5120).rankId = kColonel;  // Confederate brigade target 1008 (Brigadier Gen)
    a.leader(5120).u8 = 99;            // capped
    Pass p = build(a);
    ScriptedRng rng({0, 1, 2, 0, 0, 0, 1, 1, 2});
    const InterludeReport rep = p.run(rng);
    CHECK(rng.calls == Calls(9, {0, 2}));
    CHECK(p.L(5120).rankId == kBrigGen);
    CHECK(p.L(5120).rankIdx == 7);
    CHECK(p.L(5120).u6 == 64);
    CHECK(p.L(5120).u7 == 63);
    CHECK(p.L(5120).u8 == 99);
    CHECK(contains(rep.text[0], kPromotionsHeader + "Evander Law\tLaw's Bde\tBrigadier Gen\n"));
}

// --- the delta tables (#202; pins-interlude §2.1, pins-gaps §1.3) --------------------------------

TEST_CASE("the delta tables (#202): the heal delta, newly out and the promotion's +1s, by army index, mints "
          "included",
          "[stage41][interlude]") {
    Army a;
    a.leader(5121).health = 80;        // -25 -> 55: newly out; regiment 121 refilled by a mint
    a.leader(5122).health = 80;        // +25 -> clamped to 99: the delta is the applied +19
    a.leader(5120).rankId = kColonel;  // promoted (Confederate brigade target 1008)
    a.leader(5120).u8 = 99;            // capped: its two draws add nothing
    Pass p = build(a);
    ScriptedRng rng({0, 7, 50, 0, 1, 2, 0, 0, 0, 1, 1, 2});  // 5121, the mint, 5122; then 5120's nine
    const InterludeReport rep = p.run(rng);
    REQUIRE(p.st.leaders.size() == 6);
    REQUIRE(rep.leaderDeltas.size() == 6);  // the mint's row too
    CHECK(rep.leaderDeltas[size_t(p.leader(5121))] == LeaderDelta{-25, 0, 0, 0, true});
    CHECK(rep.leaderDeltas[size_t(p.leader(5122))] == LeaderDelta{19, 0, 0, 0, false});
    CHECK(rep.leaderDeltas[size_t(p.leader(5120))] == LeaderDelta{0, 4, 3, 0, false});  // u6 +4, u7 +3
    CHECK(p.L(5120).u6 == 64);
    CHECK(rep.leaderDeltas[size_t(p.leader(5100))] == LeaderDelta{});
    CHECK(rep.leaderDeltas[5] == LeaderDelta{});
    // The pass writes no org row (004aae70 is growth's), but the table spans the army.
    CHECK(rep.orgDeltas == std::vector<OrgDelta>(p.st.orgs.size()));
}

TEST_CASE("promotions: a regiment at scale 2 is promoted, with its draws, but its line is suppressed (4ab7b8)",
          "[stage40][interlude]") {
    Army a;
    a.leader(5121).rankId = kLtCol;  // regiment target 1009
    SECTION("scale 2: suppressed") {
        Pass p = build(a, 2);
        ScriptedRng rng({});
        const InterludeReport rep = p.run(rng);
        CHECK(rng.calls.size() == 9);
        CHECK(p.L(5121).rankId == kColonel);
        CHECK(!contains(rep.text[0], "Promotions"));
    }
    SECTION("scale 3: written") {
        Pass p = build(a, 3);
        ScriptedRng rng({});
        const InterludeReport rep = p.run(rng);
        CHECK(contains(rep.text[0], kPromotionsHeader + "William Oates\t15th AL Reg\tColonel\n"));
    }
}

TEST_CASE("promotions: the org gates (4ab67b..4ab755)", "[stage40][interlude]") {
    Army a;
    a.leader(5122).rankId = kLtCol;  // regiment 122 has no unit of its own
    a.leader(5110).rankId = kBrigGen;  // division target 1007
    SECTION("scale 2: a regiment needs its brigade to have a unit, not itself") {
        Pass p = build(a, 2);
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.L(5122).rankId == kColonel);
        CHECK(p.L(5110).rankId == kBrigGen);  // the division has no unit and no attachment
        CHECK(rng.calls.size() == 9);
    }
    SECTION("scale 3: a regiment needs a unit of its own, or an attached-org commander as f18") {
        Pass p = build(a, 3);
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.L(5122).rankId == kLtCol);
        CHECK(rng.calls.empty());
    }
    SECTION("+0x9c: an f18 commanding an org a unit's f22 names makes a unitless org eligible") {
        // Longstreet also commands reserve brigade 99, which the regiment unit's f22 names: the
        // resolver flags him (+0x9c). The corps has no unit; his own org (+0x88) is still the
        // corps, the last naming him, so the corps target (Lieutenant Gen) applies.
        a.leader(5100).rankId = kMajGen;
        a.leaders.push_back(leaderRec(5300, "Reserve Man", kBrigGen));
        OrgRecord reserve = orgRec(99, "Reserve Bde", 2, {100, 110, 99}, 5100);
        reserve.u18 = 5300;
        a.orgs.insert(a.orgs.begin(), reserve);
        SECTION("attached") {
            a.units[1].attachedOrgId = 99;
            Pass p = build(a, 2);
            ScriptedRng rng({});
            p.run(rng);
            CHECK(p.L(5100).rankId == kLtGen);
        }
        SECTION("not attached") {
            Pass p = build(a, 2);
            ScriptedRng rng({});
            p.run(rng);
            CHECK(p.L(5100).rankId == kMajGen);
        }
    }
}

TEST_CASE("promotions: the f18 leader must be alive and not out; the target is read at the level of his own "
          "org (+0x88), not the promoting org's",
          "[stage40][interlude]") {
    Army a;
    a.leader(5120).rankId = kColonel;
    SECTION("out of action") {
        Pass p = build(a);
        p.L(5120).outOfAction = true;
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.L(5120).rankId == kColonel);
        CHECK(rng.calls.empty());
    }
    SECTION("his own org is a regiment, whose target he already holds") {
        a.org(121).leaderPool = Pool{5120, kNoneId, kNoneId, kNoneId};  // 121 follows 120: his last naming org
        Pass p = build(a);
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.L(5120).rankId == kColonel);
        CHECK(rng.calls.empty());
    }
}

TEST_CASE("promotions: a vacated f18 is skipped (DEVIATION #189)", "[stage40][interlude]") {
    Army a;
    a.leader(5120).rankId = kColonel;
    Pass p = build(a);
    p.st.orgs[kBrigade].u18LeaderIdx = -1;  // the battle-end vacate
    ScriptedRng rng({});
    p.run(rng);
    CHECK(p.L(5120).rankId == kColonel);
    CHECK(rng.calls.empty());
}

// --- §2.5 returns to duty (004ac790) -----------------------------------------------------------

TEST_CASE("returns to duty: 632, and 004ac790 sends the temporary commander back to his f18 org and "
          "reinstates the returning leader",
          "[stage40][interlude]") {
    // Law (f18 of 120) was hospitalised; Oates (f18 of 121) took the brigade; a pool leader took 121.
    Army a;
    a.leaders.push_back(leaderRec(5201, "John Cussons", kCaptain));
    Pass p = build(a);
    const int law = p.leader(5120), oates = p.leader(5121), cussons = p.leader(5201);
    p.L(5120).outOfAction = true;
    p.st.orgs[kBrigade].commanderIdx = oates;
    p.st.orgs[kRegiment].commanderIdx = cussons;
    deriveHomeOrgIds(p.st);
    ScriptedRng rng({});
    const InterludeReport rep = p.run(rng);
    CHECK(contains(rep.text[0], kReplacements +
                                    "Brigadier Gen Evander Law has fully recovered and will return to active duty.  "
                                    "The temporary commander of Law's Bde, Colonel William Oates, will return to "
                                    "his former post.\n\n"));
    CHECK(p.st.orgs[kBrigade].commanderIdx == law);
    CHECK(!p.L(5120).outOfAction);
    // Oates's own return (the recursion): 121's f18 is he, its commander Cussons has no f18 org,
    // so Cussons goes into 121's pool and Oates takes 121 back (DEVIATION #201; the original leaves
    // Cussons in command).
    CHECK(p.st.orgs[kRegiment].commanderIdx == oates);
    CHECK(p.st.orgs[kRegiment].poolIdx[0] == cussons);
    CHECK(p.L(5121).homeOrgId == 121);
}

TEST_CASE("A recovered commander closes a cycle of temporary posts", "[interlude][campaign424]") {
    for (bool thirdPost : {false, true}) {
        CAPTURE(thirdPost);
        Army a;
        Pass p = build(a);
        const int law = p.leader(5120), oates = p.leader(5121), other = p.leader(5122);
        p.L(5120).outOfAction = true;
        p.st.orgs[kBrigade].commanderIdx = oates;
        p.st.orgs[kRegiment].commanderIdx = thirdPost ? other : law;
        if (thirdPost) p.st.orgs[kRegiment2].commanderIdx = law;
        ScriptedRng rng({});
        p.run(rng);
        CHECK_FALSE(p.L(5120).outOfAction);
        CHECK(p.st.orgs[kBrigade].commanderIdx == law);
        CHECK(p.st.orgs[kRegiment].commanderIdx == oates);
        CHECK(p.st.orgs[kRegiment2].commanderIdx == other);
        CHECK(p.L(5120).homeOrgId == 120);
        CHECK(p.L(5121).homeOrgId == 121);
        CHECK(p.L(5122).homeOrgId == 122);
        CHECK(rng.calls.empty());
    }
}

TEST_CASE("A temporary commander returns to a vacant regiment only when free", "[interlude][campaign417]") {
    // BIGEAST entering Cross3: the division comes after its regiments in the
    // table. A commander named by both gets the division as his refill org.
    Army a;
    std::swap(a.orgs[kDivision], a.orgs[kRegiment2]);
    a.leader(5122).rankId = kLtCol;  // the second regiment loses the seniority test
    constexpr int division = kRegiment2;
    for (const bool commandsDivision : {false, true}) {
        CAPTURE(commandsDivision);
        Pass p = build(a);
        const int law = p.leader(5120), oates = p.leader(5121);
        p.L(5120).outOfAction = true;
        p.st.orgs[kBrigade].commanderIdx = oates;
        p.st.orgs[kRegiment].commanderIdx = -1;
        if (commandsDivision) p.st.orgs[division].commanderIdx = oates;
        deriveHomeOrgIds(p.st);
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.st.orgs[kBrigade].commanderIdx == law);
        CHECK(p.st.orgs[kRegiment].u18LeaderIdx == oates);
        CHECK(p.st.orgs[kRegiment].commanderIdx == (commandsDivision ? -1 : oates));
        if (!commandsDivision) continue;

        // A second command for Oates would send the brigade refill back
        // to the division indefinitely when the corps is filled.
        REQUIRE(p.st.orgs[division].commanderIdx == oates);
        p.st.orgs[kCorps].commanderIdx = -1;
        p.st.orgs[kCorps].u18LeaderIdx = -1;
        p.st.orgs[division].u18LeaderIdx = oates;
        deriveHomeOrgIds(p.st);
        REQUIRE(fillOrgCommand(p.st, kCorps, rng));
        CHECK(p.st.orgs[kCorps].commanderIdx == oates);
        CHECK(p.st.orgs[division].commanderIdx == law);
    }
}

TEST_CASE("004ac790: a returning leader who is not his org's f18 goes into its pool; with no room his "
          "+0x84 is cleared",
          "[stage40][interlude]") {
    Army a;
    a.leaders.push_back(leaderRec(5201, "John Cussons", kCaptain));
    a.org(122).leaderPool = Pool{5201, kNoneId, kNoneId, kNoneId};
    SECTION("room: the pool takes L (DEVIATION #197; the original pushes his +0x84, an org id)") {
        a.org(122).leaderPool = kEmptyPool;  // no org names him; his sticky +0x84 is 122
        Pass p = build(a);
        p.L(5201).homeOrgId = 122;
        p.L(5201).outOfAction = true;
        ScriptedRng rng({});
        p.run(rng);
        CHECK(!p.L(5201).outOfAction);
        CHECK(p.st.orgs[kRegiment2].poolIdx == Pool{p.leader(5201), -1, -1, -1});
    }
    SECTION("a leader whose id equals the org id is not pushed (the faithful write would push him)") {
        a.org(122).leaderPool = kEmptyPool;
        a.leaders.push_back(leaderRec(122, "Odd Id", kCaptain));
        Pass p = build(a);
        p.L(5201).homeOrgId = 122;
        p.L(5201).outOfAction = true;
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.st.orgs[kRegiment2].poolIdx == Pool{p.leader(5201), -1, -1, -1});
    }
    SECTION("already in the pool: he keeps his one slot (DEVIATION #197)") {
        Pass p = build(a);
        p.L(5201).outOfAction = true;
        ScriptedRng rng({});
        p.run(rng);
        CHECK(!p.L(5201).outOfAction);
        CHECK(p.st.orgs[kRegiment2].poolIdx == Pool{p.leader(5201), -1, -1, -1});
    }
    SECTION("no room") {
        a.leaders.push_back(leaderRec(5202, "A", kCaptain));
        a.leaders.push_back(leaderRec(5203, "B", kCaptain));
        a.leaders.push_back(leaderRec(5204, "C", kCaptain));
        a.org(122).leaderPool = Pool{5201, 5202, 5203, 5204};
        Pass p = build(a);
        p.L(5201).outOfAction = true;
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.L(5201).homeOrgId == kNoneId);
    }
}

TEST_CASE("returns to duty at a vacated post: no 632, no temporary commander to send back, L takes the post "
          "back (DEVIATION #189, #201)",
          "[stage40][interlude]") {
    Army a;
    Pass p = build(a);
    p.L(5120).outOfAction = true;
    p.st.orgs[kBrigade].commanderIdx = -1;  // the vacate dropped a mint
    ScriptedRng rng({});
    const InterludeReport rep = p.run(rng);
    // No line, and no 700 header with nothing under it; Law, the f18, takes the vacant post back.
    CHECK(!contains(rep.text[0], "has fully recovered"));
    CHECK(!contains(rep.text[0], "Replacements"));
    CHECK(p.st.orgs[kBrigade].commanderIdx == p.leader(5120));
    CHECK(!p.L(5120).outOfAction);
}

TEST_CASE("returns to duty when the temporary commander is no org's f18: he goes to the pool (or loses his "
          "+0x84), and the returning leader takes his post back (DEVIATION #201)",
          "[stage40][interlude]") {
    // Law (f18 of 120) was hospitalised; Cussons, a pool leader with no f18 org, took the brigade.
    Army a;
    a.leaders.push_back(leaderRec(5201, "John Cussons", kCaptain));
    SECTION("room in the pool: Cussons goes there") {
        Pass p = build(a);
        const int law = p.leader(5120), cussons = p.leader(5201);
        p.L(5120).outOfAction = true;
        p.st.orgs[kBrigade].commanderIdx = cussons;
        deriveHomeOrgIds(p.st);
        ScriptedRng rng({});
        const InterludeReport rep = p.run(rng);
        CHECK(contains(rep.text[0], "Brigadier Gen Evander Law has fully recovered and will return to active duty."));
        CHECK(p.st.orgs[kBrigade].commanderIdx == law);
        CHECK(p.st.orgs[kBrigade].u18LeaderIdx == law);
        CHECK(p.st.orgs[kBrigade].poolIdx[0] == cussons);
        CHECK(!p.L(5120).outOfAction);
    }
    SECTION("a full pool: Cussons's +0x84 is cleared, and Law still takes the brigade back") {
        a.leaders.push_back(leaderRec(5202, "A", kCaptain));
        a.leaders.push_back(leaderRec(5203, "B", kCaptain));
        a.leaders.push_back(leaderRec(5204, "C", kCaptain));
        a.leaders.push_back(leaderRec(5205, "D", kCaptain));
        a.org(120).leaderPool = Pool{5202, 5203, 5204, 5205};
        Pass p = build(a);
        const int law = p.leader(5120), cussons = p.leader(5201);
        p.L(5120).outOfAction = true;
        p.st.orgs[kBrigade].commanderIdx = cussons;
        deriveHomeOrgIds(p.st);
        ScriptedRng rng({});
        p.run(rng);
        CHECK(p.st.orgs[kBrigade].commanderIdx == law);
        CHECK(p.L(5201).homeOrgId == kNoneId);
    }
}

// --- §2.6 temporary commands -------------------------------------------------------------------

TEST_CASE("temporary commands: 633 for a leader out, wounded this battle, health 20..98; no state change",
          "[stage40][interlude]") {
    Army a;
    a.leader(5120).health = 60;
    Pass p = build(a);
    p.L(5120).outOfAction = p.L(5120).woundedThisBattle = true;
    p.st.orgs[kBrigade].commanderIdx = p.leader(5121);
    ScriptedRng rng({25});  // heal +0: 60
    const InterludeReport rep = p.run(rng);
    CHECK(contains(rep.text[0], kReplacements +
                                    "Colonel William Oates has temporarily assumed command of Law's Bde due to the "
                                    "hospitalization of Brigadier Gen Evander Law.\n\n"));
    CHECK(p.st.orgs[kBrigade].commanderIdx == p.leader(5121));
    SECTION("a vacated post: no line, and no header with nothing under it (DEVIATION #189)") {
        Pass q = build(a);
        q.L(5120).outOfAction = q.L(5120).woundedThisBattle = true;
        q.st.orgs[kBrigade].commanderIdx = -1;
        ScriptedRng rng2({25});
        const std::string text = q.run(rng2).text[0];
        CHECK(!contains(text, "temporarily assumed"));
        CHECK(!contains(text, "Replacements"));
    }
}

// --- §2.7 deaths and retirements ---------------------------------------------------------------

TEST_CASE("634: a leader killed this battle; his replacement becomes the permanent commander, and the org "
          "named for him is renamed for the new one (640)",
          "[stage40][interlude]") {
    Army a;
    a.leader(5120).health = 0;
    Pass p = build(a);
    p.L(5120).woundedThisBattle = true;
    const int oates = p.leader(5121);
    p.st.orgs[kBrigade].commanderIdx = oates;  // replaced in battle
    ScriptedRng rng({});
    const InterludeReport rep = p.run(rng);
    CHECK(contains(rep.text[0],
                   kReplacements +
                       "\nBrigadier Gen Evander Law of Law's Bde suffered a mortal wound while courageously "
                       "leading his troops in battle.\nHis unit is now led by Colonel William Oates.\n"
                       "Colonel William Oates has been transferred to take command of Law's Bde, which will now be "
                       "known as Oates's Bde.\n\n"));
    CHECK(p.st.orgs[kBrigade].name == "Oates's Bde");
    CHECK(p.st.orgs[kBrigade].commanderIdx == oates);
    CHECK(p.st.orgs[kBrigade].u18LeaderIdx == oates);
    CHECK(rng.calls.empty());  // 634 has no fill
}

TEST_CASE("634 at a vacated post fills it through 004ad5b0 (DEVIATION #189)", "[stage40][interlude]") {
    Army a;
    a.leader(5120).health = 0;
    Pass p = build(a);
    p.L(5120).woundedThisBattle = true;
    p.st.orgs[kBrigade].commanderIdx = -1;
    ScriptedRng rng({});
    p.run(rng);
    // The tier chain: the brigade's senior subordinate commander (tier 2), Oates, first of two
    // colonels; his regiment is refilled by a mint (one draw).
    CHECK(p.st.orgs[kBrigade].commanderIdx == p.leader(5121));
    CHECK(p.st.orgs[kBrigade].u18LeaderIdx == p.leader(5121));
    CHECK(rng.calls == Calls{{0, 19}});
}

TEST_CASE("636: a leader who died in hospital (health 0, out, not wounded this battle): his org is refilled",
          "[stage40][interlude]") {
    Army a;
    a.leaders.push_back(leaderRec(5201, "John Cussons", kCaptain));
    a.org(122).leaderPool = Pool{5201, kNoneId, kNoneId, kNoneId};
    a.leader(5122).health = 0;
    Pass p = build(a);
    p.L(5122).outOfAction = true;
    ScriptedRng rng({});
    const InterludeReport rep = p.run(rng);
    CHECK(contains(rep.text[0], "\nColonel James Sheffield of the 48th AL Reg, after a valiant struggle, perished in "
                                "a field hospital, having finally succumbed to the horrible wounds he received in "
                                "combat.\nHis unit is now led by Captain John Cussons.\n"));
    CHECK(p.st.orgs[kRegiment2].commanderIdx == p.leader(5201));
    CHECK(p.st.orgs[kRegiment2].u18LeaderIdx == p.leader(5201));
    CHECK(!p.L(5122).outOfAction);
}

TEST_CASE("637: health 1..19 retires the leader (health := 0); his org is refilled only if he commands it",
          "[stage40][interlude]") {
    Army a;
    a.leaders.push_back(leaderRec(5201, "John Cussons", kCaptain));
    a.org(122).leaderPool = Pool{5201, kNoneId, kNoneId, kNoneId};
    a.leader(5122).health = 15;
    SECTION("he commands it: filled") {
        Pass p = build(a);
        p.L(5122).outOfAction = true;
        ScriptedRng rng({25});  // heal +0
        const InterludeReport rep = p.run(rng);
        CHECK(p.L(5122).health == 0);
        CHECK(contains(rep.text[0], "\nColonel James Sheffield of the 48th AL Reg, fortunate to have survived the "
                                    "amputation of his leg, has retired from active service.\n"));
        CHECK(p.st.orgs[kRegiment2].commanderIdx == p.leader(5201));
    }
    SECTION("someone else commands it: no fill; that commander becomes permanent") {
        Pass p = build(a);
        p.L(5122).outOfAction = true;
        p.st.orgs[kRegiment2].commanderIdx = p.leader(5121);
        ScriptedRng rng({25});
        p.run(rng);
        CHECK(p.st.orgs[kRegiment2].commanderIdx == p.leader(5121));
        CHECK(p.st.orgs[kRegiment2].u18LeaderIdx == p.leader(5121));
        CHECK(p.st.orgs[kRegiment2].poolIdx[0] == p.leader(5201));
    }
    SECTION("a vacated post is filled (DEVIATION #189)") {
        Pass p = build(a);
        p.L(5122).outOfAction = true;
        p.st.orgs[kRegiment2].commanderIdx = -1;
        ScriptedRng rng({25});
        p.run(rng);
        CHECK(p.st.orgs[kRegiment2].commanderIdx == p.leader(5201));
    }
}

TEST_CASE("the 640 copy keeps 0x27 characters of the new name", "[stage40][interlude]") {
    Army a;
    a.leader(5120).health = 0;
    a.leader(5121).name = "William Calvin Oatesoatesoatesoatesoatesoates";
    Pass p = build(a);
    p.L(5120).woundedThisBattle = true;
    p.st.orgs[kBrigade].commanderIdx = p.leader(5121);
    ScriptedRng rng({});
    const InterludeReport rep = p.run(rng);
    const std::string full = "Oatesoatesoatesoatesoatesoates's Bde";
    CHECK(full.size() < 0x27);
    a.leader(5121).name = "W " + std::string(40, 'x');
    Pass q = build(a);
    q.L(5120).woundedThisBattle = true;
    q.st.orgs[kBrigade].commanderIdx = q.leader(5121);
    ScriptedRng rng2({});
    const InterludeReport rep2 = q.run(rng2);
    CHECK(q.st.orgs[kBrigade].name == std::string(39, 'x'));
    CHECK(contains(rep2.text[0], "which will now be known as " + std::string(40, 'x') + "'s Bde.\n\n"));
    CHECK(p.st.orgs[kBrigade].name == full);
    CHECK(contains(rep.text[0], full));
}

// --- §2.9 and both sides ------------------------------------------------------------------------

TEST_CASE("the pass clears +0x94 on every leader at its end (4ac747), and writes each side's own report",
          "[stage40][interlude]") {
    Army a;
    a.leaders.push_back(leaderRec(9100, "Union Man", kColonel));
    a.leaders.back().side = 1;
    Pass p = build(a);
    p.L(5121).woundedThisBattle = true;
    p.L(9100).woundedThisBattle = true;
    ScriptedRng rng({});
    const InterludeReport rep = p.run(rng);
    for (const LeaderState& l : p.st.leaders) CHECK(!l.woundedThisBattle);
    CHECK(rep.text[0].rfind(kHealthHeader, 0) == 0);
    CHECK(rep.text[1] == kHealthHeader);
}

// --- the predicates against interlude_corpus.py --------------------------------------------------

namespace {

struct StemCounts {
    const char* stem;
    int renameCandidates, promotionCandidates;
};

}  // namespace

TEST_CASE("corpus: the 640 rename and 004ac990 promotion predicates match interlude_corpus.py's candidates",
          "[stage40][interlude][corpus]") {
    const std::filesystem::path root = test::corpusDataRoot() / "CWG2DATA";
    if (!std::filesystem::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const BranchTable branches = loadBranchTable(paths.spreadDir() / "BRANCH.TXT");
    const RankTable ranks = loadRankTable(paths.spreadDir() / "RANK.TXT");
    // interlude_corpus.py's rename_cand and promo_cand for these stems (2026-12-04).
    for (const StemCounts& c : {StemCounts{"BULL1", 20, 48}, StemCounts{"KERNH", 12, 74},
                                StemCounts{"SHILOH2", 70, 107}}) {
        CAPTURE(c.stem);
        const std::vector<OrgRecord> orgs = loadOrgs(paths.scenarioDir() / (std::string(c.stem) + ".ORG"));
        const std::vector<LeaderRecord> leaders = loadLeaders(paths.scenarioDir() / (std::string(c.stem) + ".LDR"));
        int renames = 0, promotions = 0;
        for (const OrgRecord& o : orgs) {
            const LeaderRecord* l = nullptr;
            for (const LeaderRecord& cand : leaders)
                if (cand.id == o.u18) l = &cand;  // the last row with the id
            if (!l || o.orgLevel < 0 || o.orgLevel > 3) continue;
            const int row = branches.indexOfId(l->branchId);
            if (row < 0 || (l->side != 0 && l->side != 1)) continue;
            const int target = std::max(
                ranks.indexOfId(branches.rows[size_t(row)].targetRankId[branchEchelonSlot(l->side, o.orgLevel)]), 0);
            if (ranks.indexOfId(l->rankId) > target) ++promotions;
            if (genericOrgName(l->name, branches, row, o.orgLevel) == o.name) ++renames;
        }
        CHECK(renames == c.renameCandidates);
        CHECK(promotions == c.promotionCandidates);
    }
}

TEST_CASE("Panel edits reach the hospital report and the next campaign army", "[namecampaign149]") {
    for (const std::string& name : {std::string("Edwards"), std::string()}) {
        CAPTURE(name);
        Army a;
        a.leader(5121).health = 99;
        Pass p = build(a);
        p.L(5121).outOfAction = true;
        BattleModel model(p.set, p.st);
        REQUIRE(renameBattleLeader(model, 1, name));
        REQUIRE(renameBattleUnit(model, 1, "Edited Regiment"));
        ScriptedRng rng({});
        const auto report = runHospitalPass(model.state, p.army, p.in, rng);
        CHECK(report.text[0] == kHealthHeader + name + "\t99\tFully Recovered\n");
        foldBattleIntoArmy(p.army, model.state);
        CHECK(p.army.leaders[size_t(p.leader(5121))].name == name);
        CHECK(p.army.leaders[size_t(p.leader(5120))].name == "Evander Law");
        CHECK(p.army.orgs[kRegiment].name == "Edited Regiment");
    }
}
