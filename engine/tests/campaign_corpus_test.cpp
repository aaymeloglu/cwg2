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

// States are (stem, battleNum) per side; a choice counts once per state and column, and each of its
// tokens is walked (btl_walk.py's counts()).
WalkCounts walk(const BattleTable& table, int side, const std::set<std::string>& scenarioFiles,
                std::vector<std::string>& missing) {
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
                    stack.push_back({a.nextStem, run.battleNum});
                    break;
                case CampaignStep::kChoice:
                    ++out.choices;
                    for (const std::string& stem2 : a.choices) {
                        CampaignRun picked = run;
                        commitBattleChoice(picked, stem2);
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
