// Stage 42 (docs/superpowers/plans/2026-12-05-stage42-armory.md), lane A: the Armory's logic
// (re/export/stage42-evidence/pins-armory-logic.md, "AL").
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include "corpus_util.h"

#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "gamedata/turn_schedule.h"

using namespace cwg2;

namespace {

std::filesystem::path corpusRoot() { return test::corpusDataRoot() / "CWG2DATA"; }
bool haveCorpus() { return std::filesystem::exists(corpusRoot()); }

}  // namespace

// --- A1: 004704a0's year (AL §3) -----------------------------------------------------------------

TEST_CASE("yearIndexAtTurn walks STONES across Dec 31 1862 and keeps BULL1 in 1861", "[stage42][corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const GameDataPaths paths{corpusRoot()};
    // Every STONES .SCF: fmonth=11 fday=30 fyear=1 ftime=4 (Dec 31 1862, slot 4) over TURNTIME's 29
    // slots, 81 turns. Turn t sits at slot 4 + t - 1, so the first day boundary is turn 26: slot 29
    // wraps, day 31 reaches December's 31 and the month passes 11.
    for (const char* stem : {"STONES1", "STONES2", "STONES3H", "STONES4", "STONES5"}) {
        INFO(stem);
        const ScenarioInfo info = loadScenarioInfo(paths.scenarioDir() / (std::string(stem) + ".SCF"));
        REQUIRE(battleTurnCount(paths, info) == 81);
        CHECK(yearIndexAtTurn(paths, info, 1) == 1);
        CHECK(yearIndexAtTurn(paths, info, 25) == 1);
        CHECK(yearIndexAtTurn(paths, info, 26) == 2);
        CHECK(yearIndexAtTurn(paths, info, 81) == 2);
    }
    // BULL1: July 21 1861, ftime 8, 48 turns, one day boundary and no month end.
    const ScenarioInfo bull = loadScenarioInfo(paths.scenarioDir() / "BULL1.SCF");
    for (const int turn : {1, 22, 48}) CHECK(yearIndexAtTurn(paths, bull, turn) == 0);
}
