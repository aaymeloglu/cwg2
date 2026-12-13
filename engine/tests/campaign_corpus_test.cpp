// Stage 39 PR 1 (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md), lane A2: every
// shipped campaign walked through advanceCampaign from both sides over every outcome column.
// The counts are re/export/stage39-evidence/btl_walk.py's `--counts --fix179` output; without the
// #179 cell the script reports All West side 1 at 293 states with one failed lookup (Stones4 at
// battle 10), the dead end the ruling removes.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "assets/parse_util.h"
#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "rules/campaign_army.h"
#include "rules/campaign_run.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

struct WalkCounts {
    int states = 0, choices = 0, ends = 0, notFound = 0;
    bool operator==(const WalkCounts&) const = default;
};

using Edge = std::pair<std::string, std::string>;

// States are (stem, battleNum) per side; a choice counts once per state and column, and each of its
// tokens is walked (btl_walk.py's counts()). `edges` collects each (stem, next stem) once, compared
// case-insensitively (reload_corpus.py's campaign_graph).
WalkCounts walk(const BattleTable& table, int side, const std::set<std::string>& scenarioFiles,
                std::vector<std::string>& missing, std::vector<Edge>* edges = nullptr) {
    std::set<Edge> edgeSeen;
    const auto edge = [&](const std::string& from, const std::string& to) {
        if (edges && edgeSeen.insert({lower(from), lower(to)}).second) edges->push_back({from, to});
    };
    WalkCounts out;
    std::set<std::pair<std::string, int>> seen;
    std::vector<std::pair<std::string, int>> stack{{firstBattleStem(table), 0}};
    while (!stack.empty()) {
        const auto [stem, battleNum] = stack.back();
        stack.pop_back();
        if (!seen.insert({lower(stem), battleNum}).second) continue;
        ++out.states;
        for (const char* ext : {".nsc", ".scf", ".org", ".ldr", ".udt"})
            if (!scenarioFiles.count(lower(stem) + ext)) missing.push_back(stem + ext);
        for (int column = 1; column <= 5; ++column) {
            CampaignRun run = startCampaign(CampaignInfo{}, table, side);
            run.currentStem = stem;
            run.battleNum = battleNum;
            const CampaignAdvance a = advanceCampaign(run, column);
            switch (a.step) {
                case CampaignStep::kNotFound:
                    ++out.notFound;
                    column = 6;  // the lookup does not depend on the column: count it once per state
                    break;
                case CampaignStep::kCampaignEnd:
                    ++out.ends;
                    break;
                case CampaignStep::kNextBattle:
                    edge(stem, a.nextStem);
                    stack.push_back({a.nextStem, run.battleNum});
                    break;
                case CampaignStep::kChoice:
                    ++out.choices;
                    for (const std::string& stem2 : a.choices) {
                        CampaignRun picked = run;
                        commitBattleChoice(picked, stem2);
                        edge(stem, picked.currentStem);
                        stack.push_back({picked.currentStem, picked.battleNum});
                    }
                    break;
            }
        }
    }
    return out;
}

}  // namespace

TEST_CASE("corpus: every campaign path, both sides, every column, matches btl_walk.py", "[corpus][stage39]") {
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};

    std::set<std::string> scenarioFiles;
    for (const auto& e : fs::directory_iterator(paths.scenarioDir()))
        scenarioFiles.insert(lower(e.path().filename().string()));

    // btl_walk.py --counts --fix179: {states, choices, ends, lookups failed} per .BTL and side.
    const std::map<std::pair<std::string, int>, WalkCounts> expected = {
        {{"62_east.btl", 0}, {115, 6, 87, 0}},    {{"62_east.btl", 1}, {70, 0, 38, 0}},
        {{"63_tenn.btl", 0}, {11, 0, 26, 0}},     {{"63_tenn.btl", 1}, {11, 0, 26, 0}},
        {{"all_war.btl", 0}, {1263, 378, 961, 0}}, {{"all_war.btl", 1}, {1496, 551, 1077, 0}},
        {{"alleast.btl", 0}, {176, 12, 147, 0}},  {{"alleast.btl", 1}, {96, 0, 43, 0}},
        {{"allwest.btl", 0}, {155, 9, 72, 0}},    {{"allwest.btl", 1}, {292, 33, 172, 0}},
        {{"atlanta.btl", 0}, {46, 0, 32, 0}},     {{"atlanta.btl", 1}, {78, 7, 62, 0}},
        {{"bigeast.btl", 0}, {86, 12, 115, 0}},   {{"bigeast.btl", 1}, {44, 0, 32, 0}},
        {{"bigwar.btl", 0}, {313, 217, 445, 0}},  {{"bigwar.btl", 1}, {246, 207, 311, 0}},
        {{"bigwest.btl", 0}, {39, 3, 30, 0}},     {{"bigwest.btl", 1}, {39, 3, 31, 0}},
        {{"bullrun.btl", 0}, {6, 0, 25, 0}},      {{"bullrun.btl", 1}, {6, 0, 25, 0}},
        {{"lees1st.btl", 0}, {23, 3, 55, 0}},     {{"lees1st.btl", 1}, {16, 0, 25, 0}},
        {{"lees2nd.btl", 0}, {13, 0, 32, 0}},     {{"lees2nd.btl", 1}, {11, 0, 25, 0}},
        {{"peninsu.btl", 0}, {26, 0, 35, 0}},     {{"peninsu.btl", 1}, {26, 0, 25, 0}},
        {{"shiloh.btl", 0}, {4, 0, 15, 0}},       {{"shiloh.btl", 1}, {4, 0, 15, 0}},
        {{"valley.btl", 0}, {38, 3, 54, 0}},      {{"valley.btl", 1}, {26, 0, 27, 0}},
        {{"vicks.btl", 0}, {33, 0, 25, 0}},       {{"vicks.btl", 1}, {51, 3, 59, 0}},
        {{"wildern.btl", 0}, {3, 0, 13, 0}},      {{"wildern.btl", 1}, {1, 0, 5, 0}},
    };

    int campaigns = 0;
    for (const auto& e : fs::directory_iterator(paths.campaignDir())) {
        if (lower(e.path().extension().string()) != ".cmp") continue;
        ++campaigns;
        const CampaignFiles files = loadCampaignFiles(e.path());
        const std::string btl = lower(files.info.database);
        // The save's cmp= is the .CMP's own campaign= name (CampaignSave), so it must name this file.
        CHECK(equalsIgnoreCase(files.info.fileName, e.path().filename().string()));
        for (int side : {0, 1}) {
            INFO(btl << " side " << side);
            std::vector<std::string> missing;
            const WalkCounts got = walk(files.table, side, scenarioFiles, missing);
            CHECK(missing.empty());
            CHECK(got.notFound == 0);
            const auto it = expected.find({btl, side});
            REQUIRE(it != expected.end());
            CHECK(got.states == it->second.states);
            CHECK(got.choices == it->second.choices);
            CHECK(got.ends == it->second.ends);
        }
    }
    CHECK(campaigns == 17);
}

namespace {

// reload_corpus.py's canonical path: the player's major victory each time (side 0 column 1, side 1
// column 5), a choice's first token, from the first battle.
std::vector<std::string> canonicalPath(const BattleTable& table, int side) {
    CampaignRun run = startCampaign(CampaignInfo{}, table, side);
    std::vector<std::string> path{run.currentStem};
    while (run.battleNum <= 40) {
        const CampaignAdvance a = advanceCampaign(run, side == 0 ? 1 : 5);
        if (a.step == CampaignStep::kChoice)
            commitBattleChoice(run, a.choices.front());
        else if (a.step != CampaignStep::kNextBattle)
            break;
        path.push_back(run.currentStem);
    }
    return path;
}

// The stems' roster files, parsed once. `raw` is dropped: the reload reads only typed fields.
class RosterCache {
public:
    explicit RosterCache(const GameDataPaths& paths) : paths_(paths) {}
    const RosterRecords& get(const std::string& stem) {
        auto [it, added] = cache_.try_emplace(lower(stem));
        if (added) {
            it->second = loadRosterRecords(findScenarioManifestByStem(paths_, stem));
            for (auto& u : it->second.units) u.raw.clear();
            for (auto& l : it->second.leaders) l.raw.clear();
            for (auto& o : it->second.orgs) o.raw.clear();
        }
        return it->second;
    }

private:
    const GameDataPaths& paths_;
    std::map<std::string, RosterRecords> cache_;
};

int vacantOrgs(const CampaignArmy& army) {
    return int(std::count_if(army.orgs.begin(), army.orgs.end(), [](const OrgRecord& o) { return o.leaderId == kNoneId; }));
}

// reload_corpus.py's step(): the merges, then regeneration and the org->unit copy. The model runs no
// vacancy fill, so neither does this.
void reloadStep(CampaignArmy& army, const RosterRecords& next, int side, const std::vector<CompactWeapon>& weapons,
                ReloadCounts& c, int& vacanciesNew, int& drawn) {
    const int before = vacantOrgs(army);
    mergeOrgs(army, next.orgs, side, &c);
    mergeLeaders(army, next.leaders, &c);
    vacanciesNew += vacantOrgs(army) - before;
    std::vector<int> orgWeapons = resolveOrgWeapons(army, weapons);
    CrtRng rng(1);
    regenerateRegiments(army, weapons, orgWeapons, rng, &c);
    drawn += rng.draws();
    std::vector<UnitRecord> units = next.units;
    copyOrgToUnits(army, orgWeapons, units, weapons, &c);
}

}  // namespace

TEST_CASE("corpus: the reload's counts over every campaign edge match reload_corpus.py --counts --fix192",
          "[corpus][stage40]") {
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    std::set<std::string> scenarioFiles;
    for (const auto& e : fs::directory_iterator(paths.scenarioDir()))
        scenarioFiles.insert(lower(e.path().filename().string()));
    const std::vector<CompactWeapon> weapons = compactWeapons(loadSpreadTable(paths.spreadDir() / "WEAPON.TXT"));
    RosterCache rosters(paths);

    ReloadCounts pair, cum;
    int pairVacancies = 0, cumVacancies = 0, pairDrawn = 0, cumDrawn = 0;
    size_t maxOrgIds = 0, maxLeaderIds = 0, maxCumOrgs = 0, maxCumLeaders = 0;
    for (const auto& e : fs::directory_iterator(paths.campaignDir())) {
        if (lower(e.path().extension().string()) != ".cmp") continue;
        const CampaignFiles files = loadCampaignFiles(e.path());
        for (const int side : {0, 1}) {
            std::vector<std::string> missing;
            std::vector<Edge> edges;
            walk(files.table, side, scenarioFiles, missing, &edges);
            REQUIRE(missing.empty());
            // pair: each edge from the previous stem's pristine files.
            for (const auto& [prev, next] : edges) {
                CampaignArmy army{rosters.get(prev).orgs, rosters.get(prev).leaders};
                reloadStep(army, rosters.get(next), side, weapons, pair, pairVacancies, pairDrawn);
            }
            // cum: battle 1's files, then each canonical-path battle merged in order.
            const std::vector<std::string> path = canonicalPath(files.table, side);
            CampaignArmy army{rosters.get(path.front()).orgs, rosters.get(path.front()).leaders};
            for (size_t k = 1; k < path.size(); ++k) reloadStep(army, rosters.get(path[k]), side, weapons, cum, cumVacancies, cumDrawn);
            maxCumOrgs = std::max(maxCumOrgs, army.orgs.size());
            maxCumLeaders = std::max(maxCumLeaders, army.leaders.size());
            // CAPACITY: the ids over every stem the side can reach.
            std::set<int> orgIds, leaderIds;
            std::set<std::string> stems{lower(firstBattleStem(files.table))};
            for (const auto& [prev, next] : edges) stems.insert(lower(next));
            for (const std::string& stem : stems) {
                for (const OrgRecord& o : rosters.get(stem).orgs) orgIds.insert(o.id);
                for (const LeaderRecord& l : rosters.get(stem).leaders) leaderIds.insert(l.id);
            }
            if (orgIds.size() > maxOrgIds) {
                maxOrgIds = orgIds.size();
                maxLeaderIds = leaderIds.size();
            }
        }
    }

    // reload_corpus.py --counts --fix192's TOTAL lines (pins-reload §10). The port implements #192, so the
    // model runs with it; its regeneration writes the regiments' type unseeded, as the original's
    // regeneration always runs (without that, the cum line counts 8 of the replaces as updates).
    // TOTAL pair.
    CHECK(pair.orgUpdate + pair.orgReplace + pair.orgAppend == 6794569);
    CHECK(pair.orgUpdate == 5869536);
    CHECK(pair.orgReplace == 16503);
    CHECK(pair.orgAppend == 908530);
    CHECK(pair.cmdrNewLeader == 1271137);
    CHECK(pair.cmdrUnavailable == 0);
    CHECK(pair.cmdrSelf == 5002104);
    CHECK(pair.cmdrFree == 292611);
    CHECK(pair.cmdrPoolHit == 80736);
    CHECK(pair.cmdrOtherKept == 113340);
    CHECK(pair.appendFree == 26292);
    CHECK(pair.appendPoolHit == 1206);
    CHECK(pair.appendTake == 7143);
    CHECK(pair.poolAdd == 395987);
    CHECK(pair.poolDup == 162478);
    CHECK(pair.poolFull == 13404);
    CHECK(pair.ldrKept + pair.ldrReplaceMinted + pair.ldrAppend == 11864922);
    CHECK(pair.ldrKept == 9877192);
    CHECK(pair.ldrReplaceMinted == 0);
    CHECK(pair.ldrAppend == 1987730);
    CHECK(pairVacancies == 4586);
    CHECK(pair.brigades == 1477432);
    CHECK(pair.brigN0 == 134262);
    CHECK(pair.brigN1 == 172180);
    CHECK(pair.brigN2plus == 1170990);
    CHECK(pair.draws == 30216072);
    CHECK(pairDrawn == pair.draws);  // the draws made, not only the 6n - 1 count
    CHECK(pair.assert44a == 0);
    CHECK(pair.units == 474295);
    CHECK(pair.unitsOnLevel3 == 84959);
    CHECK(pair.unitOrgUnresolved == 0);

    // TOTAL cum.
    CHECK(cum.orgUpdate + cum.orgReplace + cum.orgAppend == 304077);
    CHECK(cum.orgUpdate == 278995);
    CHECK(cum.orgReplace == 1143);
    CHECK(cum.orgAppend == 23939);
    CHECK(cum.cmdrNewLeader == 33051);
    CHECK(cum.cmdrUnavailable == 0);
    CHECK(cum.cmdrSelf == 239249);
    CHECK(cum.cmdrFree == 19958);
    CHECK(cum.cmdrPoolHit == 3871);
    CHECK(cum.cmdrOtherKept == 6576);
    CHECK(cum.appendFree == 939);
    CHECK(cum.appendPoolHit == 74);
    CHECK(cum.appendTake == 359);
    CHECK(cum.poolAdd == 12574);
    CHECK(cum.poolDup == 5632);
    CHECK(cum.poolFull == 1219);
    CHECK(cum.ldrKept + cum.ldrReplaceMinted + cum.ldrAppend == 537751);
    CHECK(cum.ldrKept == 484332);
    CHECK(cum.ldrReplaceMinted == 0);
    CHECK(cum.ldrAppend == 53419);
    CHECK(cumVacancies == 72);
    CHECK(cum.brigades == 73353);
    CHECK(cum.brigN0 == 10666);
    CHECK(cum.brigN1 == 8739);
    CHECK(cum.brigN2plus == 53948);
    CHECK(cum.draws == 1387336);
    CHECK(cumDrawn == cum.draws);
    CHECK(cum.assert44a == 0);
    CHECK(cum.units == 19792);
    CHECK(cum.unitsOnLevel3 == 4564);
    CHECK(cum.unitOrgUnresolved == 0);
    CHECK(maxCumOrgs == 1886);
    CHECK(maxCumLeaders == 3488);

    // CAPACITY: All_War.btl's reachable ids, over the original's 3,000-org table (#195).
    CHECK(maxOrgIds == 3147);
    CHECK(maxLeaderIds == 6397);
}

TEST_CASE("All_War retains every organization beyond the original 3000 slots", "[campaign][org195]") {
    const GameDataPaths paths = cwg2::test::bundledGamePaths();
    const CampaignFiles files = loadCampaignFiles(paths.campaignDir() / "ALL_WAR.CMP");
    CampaignRun run = startCampaign(files.info, files.table, 1);
    const ArmyTables tables = loadArmyTables(paths);
    RosterCache rosters(paths);
    const auto& first = rosters.get(run.currentStem);
    run.army = CampaignArmy{first.orgs, first.leaders};
    CrtRng rng(1);
    std::set<int> expected;
    for (const auto& org : first.orgs) expected.insert(org.id);

    // One legal path, including each choice offered to side 1 along the way.
    struct Step {
        int column;
        std::string choice = {};
    };
    const Step route[] = {
        {1}, {1}, {3, "7Pines"}, {1}, {2}, {1}, {1}, {3}, {2}, {2}, {1}, {3, "VNav3h"},
        {1}, {1}, {2}, {1}, {2}, {4}, {5, "Chick3h"}, {1}, {1}, {1}, {2}, {1}, {2},
        {1}, {2}, {1}, {2}, {1},
    };
    for (const auto& [column, choice] : route) {
        CAPTURE(run.currentStem, column, choice);
        const CampaignAdvance next = advanceCampaign(run, column);
        if (choice.empty()) {
            REQUIRE(next.step == CampaignStep::kNextBattle);
        } else {
            REQUIRE(next.step == CampaignStep::kChoice);
            REQUIRE(std::find(next.choices.begin(), next.choices.end(), choice) != next.choices.end());
            commitBattleChoice(run, choice);
        }
        const auto& roster = rosters.get(run.currentStem);
        for (const auto& org : roster.orgs) expected.insert(org.id);
        reloadRoster(run.army, roster, run.side, tables, rng);
        REQUIRE(run.army.orgs.size() == expected.size());
        std::set<int> actual;
        for (const auto& org : run.army.orgs) actual.insert(org.id);
        REQUIRE(actual == expected);
    }
    CHECK(run.army.orgs.size() == 3146);
    CHECK(advanceCampaign(run, 1).step == CampaignStep::kCampaignEnd);
}
