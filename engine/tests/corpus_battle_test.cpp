// Corpus test for the battle-rendering game-data layer (Stage 5). Same
// CWG2_DATA/SKIP convention as corpus_gamedata_test.cpp; later Stage 5 tasks
// append their own corpus cases to this file.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <climits>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "battle/tile_set.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "combat_invariants.h"
#include "combat_test_util.h"  // rules_test::passWorthiness
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/orders.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
#include "rules/turn.h"
#include "rules_test_util.h"
#include "shell/save_file.h"
#include "shell/battle_restore.h"
#include "rules/org_chart.h"
#include <map>

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::rules_test::kBeginnerNoLog;
using cwg2::test::corpusDataRoot;

TEST_CASE("corpus: TILEINFO loads with the documented shape", "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const TileInfoTable t = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    std::set<int> ids;
    for (auto& r : t.rows) ids.insert(r.id);
    REQUIRE(ids.size() == 1311);             // docs/formats/tileinfo.md corpus count
    auto check = [&](int id, int page, int x, int y) {
        int row = t.rowForId(id);
        REQUIRE(row >= 0);
        REQUIRE(t.rows[row].page == page);
        REQUIRE(t.rows[row].cellX == x);
        REQUIRE(t.rows[row].cellY == y);
    };
    check(440, 6, 0, 0);
    check(472, 6, 4, 0);
    check(880, 12, 1, 0);
    check(1160, 16, 0, 0);
    // the embedded stray header loads as the sole id-479 record, degenerate 0/0/0
    int r479 = t.rowForId(479);
    REQUIRE(r479 >= 0);
    REQUIRE(t.rows[r479].page == 0);
}

TEST_CASE("corpus: TileSet resolves the pixel-verified tileinfo.md rows to real sprites", "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    TileSet tiles = TileSet::load(paths, tileInfo, /*night=*/false);

    // docs/formats/tileinfo.md "Pixel verification": these four rows were
    // eyeballed as complete, coherent sprites at exactly this rect.
    for (int id : {440, 472, 880, 1160}) {
        INFO("tile id " + std::to_string(id));
        auto cell = tiles.cellForTileId(id);
        REQUIRE(cell.has_value());
        REQUIRE(cell->w == 70);
        REQUIRE(cell->h == 60);
        REQUIRE(cell->sheet != nullptr);

        const auto first = cell->sheet->pixels[cell->srcY * cell->sheet->width + cell->srcX];
        bool allSame = true;
        for (int y = 0; y < cell->h && allSame; ++y) {
            for (int x = 0; x < cell->w; ++x) {
                if (cell->sheet->pixels[(cell->srcY + y) * cell->sheet->width + (cell->srcX + x)] != first) {
                    allSame = false;
                    break;
                }
            }
        }
        REQUIRE_FALSE(allSame);  // a real sprite, not a blank/degenerate cell
    }
}

TEST_CASE("corpus: every scenario full-loads with roster, placement, and tiles", "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() == 213);
    REQUIRE(list.problems.empty());

    // Tile-id resolution is a corpus fact, not a load-time guarantee: loadScenarioSet
    // deliberately does NOT throw on an unresolved tileId/list3 (that's a render-time
    // skip, Task 7), so this test proves the fact directly against every hex in every
    // scenario, loaded once here (shared across all scenarios — SPREAD/TILEINFO.TXT is
    // not per-scenario data).
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    static constexpr int kNoOverlay = 99999;

    size_t loadFailures = 0;
    size_t hexOutOfBounds = 0;
    size_t unresolvedTileId = 0, unresolvedOverlayId = 0;
    for (const auto& e : list.entries) {
        INFO(e.manifestPath.string());
        try {
            const ScenarioSet set = loadScenarioSet(paths, e.manifestPath);
            for (const auto& u : set.roster.units) {
                if (u.hexId == 99999 || u.arrivalTurn != 0) continue;  // not at-start
                const int col = u.hexId / 100;
                const int row = u.hexId % 100;
                if (col < 0 || col >= set.map.info.xsize || row < 0 || row >= set.map.info.ysize) {
                    INFO("unit " + std::to_string(u.id) + " hexId " + std::to_string(u.hexId));
                    ++hexOutOfBounds;
                }
            }
            for (const auto& h : set.map.hexes) {
                if (tileInfo.rowForId(h.tileId) < 0) ++unresolvedTileId;
                for (int overlayId : h.list3)
                    if (overlayId != kNoOverlay && tileInfo.rowForId(overlayId) < 0)
                        ++unresolvedOverlayId;
            }
        } catch (const std::exception& ex) {
            INFO(ex.what());
            ++loadFailures;
        }
    }
    CHECK(loadFailures == 0);
    CHECK(hexOutOfBounds == 0);
    CHECK(unresolvedTileId == 0);
    CHECK(unresolvedOverlayId == 0);
}

TEST_CASE("corpus: buildBattleState over every scenario -- no throw, counts, stat ranges (Stage 6 Task 5)",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() == 213);
    REQUIRE(list.problems.empty());

    static constexpr int kOffBoard = 99999;
    // udt.md's corpus-wide col 7-11 ranges are individually tighter (e.g.
    // col 9 is 4-99, col 10 is 50-88), but those figures come from a Stage 3
    // statistical pass, not a guaranteed per-scenario bound; this test uses
    // the plan's own "[0,100]-ish" blanket bound (Read_Arm.wri: these are
    // percentage-shaped stats) rather than assert a tighter figure udt.md
    // itself doesn't claim is exhaustive.
    static constexpr int kStatLo = 0, kStatHi = 100;

    size_t buildFailures = 0, countMismatches = 0, statOutOfRange = 0, supplyPoolMismatches = 0;
    // Stage 7 Task 2: .UDT field 18 (formation) is corpus-wide {0,1}, 2
    // distinct per udt.md's own field-18 row -- every seeded BattleUnit
    // (on-board AND pending reinforcements, both built by makeBattleUnit)
    // must land in that same domain.
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    size_t formationOutOfRange = 0;
    // #77 owner seed (pins-77.md §7; reference re/export/stage26-evidence/owner_corpus.py): .MHX field 7
    // over every hex, and the hexes whose seeded owner differs from it (the 00412b90 occupant stamp).
    std::array<size_t, 3> field7{};
    size_t seededDiffers = 0, mapsWithDiffs = 0;
    std::vector<std::string> chance5;
    for (const auto& e : list.entries) {
        INFO(e.manifestPath.string());
        try {
            const ScenarioSet set = loadScenarioSet(paths, e.manifestPath);
            const BattleState st = buildBattleState(set);

            SaveGame save;
            save.scenarioStem = e.manifestPath.stem().string();
            save.displayName = "CORPUS";
            save.state = st;
            save.rngState = StdRng(42).serializeState();
            save.aiRngState = StdRng(43).serializeState();
            std::string error;
            const auto parsed = parseSaveText(writeSaveText(save), &error);
            INFO(error);
            REQUIRE(parsed);
            CHECK(restoreBattle(*parsed, set, tileInfo).model.state == st);

            size_t differsHere = 0;
            for (const MapHex& hex : set.map.hexes) {
                if (hex.u7 >= 0 && hex.u7 <= 2) ++field7[size_t(hex.u7)];
                if (st.ownerAt(hex.hexId) == hex.u7) continue;
                ++differsHere;
                if (e.manifestPath.stem() == "CHANCE5")
                    chance5.push_back(std::to_string(hex.hexId) + ":" + std::to_string(hex.u7) + "->" +
                                      std::to_string(st.ownerAt(hex.hexId)));
            }
            seededDiffers += differsHere;
            if (differsHere) ++mapsWithDiffs;

            size_t expectedPlaced = 0;
            for (const auto& u : set.roster.units)
                if (u.hexId != kOffBoard && u.arrivalTurn == 0) ++expectedPlaced;
            if (st.units.size() != expectedPlaced) ++countMismatches;

            for (const auto& u : st.units) {
                if (u.stat7 < kStatLo || u.stat7 > kStatHi || u.stat8 < kStatLo || u.stat8 > kStatHi ||
                    u.stat9 < kStatLo || u.stat9 > kStatHi || u.stat10 < kStatLo || u.stat10 > kStatHi ||
                    u.stat11 < kStatLo || u.stat11 > kStatHi) {
                    INFO("unit rosterIndex " + std::to_string(u.rosterIndex));
                    ++statOutOfRange;
                }
                if (u.formation != 0 && u.formation != 1) {
                    INFO("unit rosterIndex " + std::to_string(u.rosterIndex));
                    ++formationOutOfRange;
                }
            }
            for (const auto& u : st.pendingReinforcements) {
                if (u.formation != 0 && u.formation != 1) {
                    INFO("pending reinforcement rosterIndex " + std::to_string(u.rosterIndex));
                    ++formationOutOfRange;
                }
            }
            // supplyPool: RESOLVED (Stage 6 dyntrace 2026-07-12, orders.md
            // §9/battle_state.h's own citations) -- buildBattleState wires
            // this straight from the sibling `.SCF`'s own `supply=
            // [Confed,Union]` key (scf.md's already-parsed
            // `ScenarioInfo::supply`), so every scenario's pool must match
            // its own file's value exactly, corpus-wide.
            if (set.info.supply.size() >= 2) {
                if (st.supplyPool[0] != set.info.supply[0] || st.supplyPool[1] != set.info.supply[1])
                    ++supplyPoolMismatches;
            }
        } catch (const std::exception& ex) {
            INFO(ex.what());
            ++buildFailures;
        }
    }
    CHECK(buildFailures == 0);
    CHECK(countMismatches == 0);
    CHECK(statOutOfRange == 0);
    CHECK(supplyPoolMismatches == 0);
    CHECK(formationOutOfRange == 0);
    // 615,462 hexes: the same 213 maps owner_corpus.py counted.
    CHECK(field7 == std::array<size_t, 3>{13269, 13737, 588456});
    CHECK(seededDiffers == 389);
    CHECK(mapsWithDiffs == 21);
    // CHANCE5's two VP hexes held by side 1 against field 7 == 0 (pins-77.md §3).
    CHECK(std::count(chance5.begin(), chance5.end(), "1409:0->1") == 1);
    CHECK(std::count(chance5.begin(), chance5.end(), "1817:0->1") == 1);
}

TEST_CASE("corpus: BULL1's seeded formation vector matches the dyntrace-pinned facts "
         "(Stage 7 Task 2)", "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);

    // re/extracted/dyntrace-2026-07-11/roster.bin (pristine BULL1 turn 1),
    // read live off g_UnitDataTable's +0xb0: exactly 6 of the 43 on-board
    // units are in formation 1 (line/mounted), the rest formation 0
    // (march/dismounted). These are the SPECIFIC unit ids the dump shows
    // deployed, not a recorded blob -- cited by name for cross-check against
    // BULL1.UDT.
    auto findById = [&](int id) -> const BattleUnit* {
        for (size_t r = 0; r < set.roster.units.size(); ++r) {
            if (set.roster.units[r].id != id) continue;
            const auto idx = st.stateIndexForRoster(int(r));
            return idx ? &st.units[size_t(*idx)] : nullptr;
        }
        return nullptr;
    };
    const std::vector<int> deployedIds = {2002, 2004, 2005, 2007, 2010, 1005};
    for (int id : deployedIds) {
        INFO("unit id " << id);
        const BattleUnit* u = findById(id);
        REQUIRE(u != nullptr);  // [INV] fixture precondition: dump-cited ids exist on-board
        CHECK(u->formation == 1);  // [RE dyntrace-2026-07-11/roster.bin +0xb0]
    }
    size_t deployedCount = 0;
    for (const auto& u : st.units)
        if (u.formation == 1) ++deployedCount;
    CHECK(deployedCount == 6);  // [RE dyntrace-2026-07-11/roster.bin +0xb0: 6/43 formation==1]
}

TEST_CASE("corpus: BULL1's supplyPool matches its own .SCF supply key exactly (10000/40000)",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);
    // Stage 6 dyntrace 2026-07-12: a pristine-turn-1 read of
    // g_SupplyPoolConfederate/g_SupplyPoolUnion against real BULL1 gave
    // exactly these two values -- the explicit regression pin for the
    // corpus-wide loop above.
    CHECK(st.supplyPool == std::array<int, 2>{10000, 40000});
}

TEST_CASE("corpus: BULL1's moralePool matches its own .SCF morale key exactly (14000/4000) -- "
         "Stage 10 Task 7/8 seed pin (battle_state.h's own moralePool citation)", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);
    // BULL1.SCF's own `morale=14000,4000` key, read directly -- the SAME
    // [Confederate, Union] order the supplyPool sibling test above pins for
    // `supply=`.
    CHECK(st.moralePool == std::array<int, 2>{14000, 4000});
}

// ---------------------------------------------------------------------------
// Tier 2 of the grounded combat harness (the owner's #340 reshape): a real-
// BULL1, seeded, multi-order, multi-turn script asserted ONLY against LOGICAL
// INVARIANTS and DETERMINISM -- never against a recorded magnitude.
//
// The prior version of this test (Stage 6 Commit E) locked in exact casualty
// numbers (men==2065/72, killed=={185,15}, wounded=={370,30}) recorded from its
// own first green run. Those were "the code does what the code does" locks:
// they passed no matter whether the numbers were RIGHT, and in fact rode
// through combat.md's still-open Task 15 fidelity gaps unchallenged. The owner
// flagged that as exactly the failure mode this harness exists to end, so every
// one of those magnitude asserts is DELETED here and CONVERTED to the invariant
// it was really standing in for:
//   * men==2065 / men==72        -> A1 conservation + A1a bounds (men accounted
//                                    for, in [0,origMen], monotonic).
//   * killed=={185,15}/wounded   -> A1d killed/wounded rounding bound.
//   * eliminated/leaders =={0,0}  -> A1c monotonic + the assertAttackInvariants
//                                    conservation term (nothing destroyed shows
//                                    up as elimDelta==0 inside conservation).
//   * the 2620/117 narrative      -> gone (a recorded starting strength is not a
//                                    fact about correct combat).
// KEPT, because they ARE decompilation-grounded facts (not replayed outputs):
// undo cleared by an attack, the currentSide/turn machinery, the fired/
// movedThisHalf half-start reset, supplyAfter==supplyBefore-1, and the
// attacker's hex staying put. The separate BULL1 supplyPool==10000/40000 test
// above STAYS untouched (a .SCF fact, not a combat output).
namespace {

// The scripted order sequence, shared by the determinism test (run twice, the
// two runs are each other's expected value) and the invariant test (run once,
// sweeping after every order). Exercises move + attack + change-formation +
// dig-in + rest + end-turn across both sides and infantry/cavalry/artillery,
// turns 1 through 3. Every order is deterministic given the seed + data, so the
// two determinism runs must land on byte-identical resulting state.
//
// The marquee move+attack is the SAME Radford's CavBde (id 1013, hex 69,38 --
// re-derived Stage 7 Task 9 hex-parity fix round: an earlier version of this
// test bound "radford" to whoever occupies hex 6834, which is actually a
// DIFFERENT unit, id 1004 "Early's Brigade" (BULL1.UDT row: id 1013's own
// hexId column reads 6938, not 6834) -- exercised live and the old #340 used;
// the surrounding orders add breadth. Orders whose legality depends on BULL1
// terrain (dig-in/rest/formation) are ATTEMPTED and swept regardless of
// accept/reject -- a rejected order changes nothing (assertStateInvariants
// still holds) and stays deterministic across runs.
void runBull1Script(cwg2::BattleState& st, const cwg2::SpreadTable& unitTypes, const cwg2::SpreadTable& weapons,
                    const cwg2::TileInfoTable& tileInfo, const cwg2::TerrFxTable& terrFx,
                    const cwg2::TransFxTable& transFx, cwg2::ScenarioMap& map, cwg2::Rng& rng) {
    using namespace cwg2;
    using cwg2::harness::assertAttackInvariants;
    using cwg2::harness::assertStateInvariants;
    UndoStack undo;
    const StatRollInputs stat = kBeginnerNoLog;

    auto findByHex = [&](int hexId) {
        for (size_t i = 0; i < st.units.size(); ++i)
            if (st.units[i].hexId == hexId) return int(i);
        return -1;
    };
    // First N side-`side` unit indices other than `exclude`, roster order (a
    // deterministic pick for the breadth orders).
    auto sideUnits = [&](int side, int exclude) {
        std::vector<int> out;
        for (size_t i = 0; i < st.units.size(); ++i)
            if (st.units[i].side == side && int(i) != exclude && st.units[i].men > 0) out.push_back(int(i));
        return out;
    };
    auto tryMove = [&](int unitIdx) {
        if (unitIdx < 0) return;
        const auto moves = legalMoves(st, unitIdx, unitTypes, map, tileInfo, terrFx, transFx);
        if (moves.empty()) return;
        int dest = INT_MAX;
        for (const auto& [hex, cost] : moves) dest = std::min(dest, hex);  // lowest-hexId legal dest: deterministic
        const BattleState before = st;
        executeMove(st, unitIdx, dest, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo);
        assertStateInvariants(before, st);
    };
    auto tryFormation = [&](int unitIdx) {
        if (unitIdx < 0) return;
        const BattleState before = st;
        applyFormationToggle(st, unitIdx, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo, kBeginnerNoLog);
        assertStateInvariants(before, st);
    };
    auto tryDigIn = [&](int unitIdx) {
        if (unitIdx < 0) return;
        const BattleState before = st;
        applyDigIn(st, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, stat, &undo);
        assertStateInvariants(before, st);
    };
    auto tryRest = [&](int unitIdx) {
        if (unitIdx < 0) return;
        const BattleState before = st;
        applyRest(st, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, stat, &undo);
        assertStateInvariants(before, st);
    };

    // 6938, NOT 6834: Radford's CavBde (id 1013) own BULL1.UDT hexId column
    // reads 6938. Hex 6834 belongs to a DIFFERENT unit (id 1004, "Early's
    // Brigade") -- a mix-up in an earlier fix round that happened to go
    // unnoticed because both units' fixture-facing behavior looked similar
    // (own re-derivation this pass, cross-checked against BULL1.UDT and
    // SPREAD/UNITTYPE.TXT directly).
    const int radford = findByHex(6938);
    const int boone = findByHex(7030);
    REQUIRE(radford >= 0);  // [INV] fixture precondition: the marquee pair is present in BULL1
    REQUIRE(boone >= 0);    // [INV]
    const std::vector<int> confedOthers = sideUnits(0, radford);
    const std::vector<int> unionUnits = sideUnits(1, -1);
    REQUIRE(confedOthers.size() >= 3);  // [INV] fixture precondition: enough units for the breadth orders
    REQUIRE(!unionUnits.empty());       // [INV]

    // ---- Turn 1, Confederate half ----
    // Destination 6931, NOT 6930: 6931 is Radford's OWN raw captured
    // post-move hex (roster_post.bin +0x8c=6931, corroborated by the +0x90/
    // +0x94 col/row mirror fields = 69/31 -- combat.md "THE 6931 ADJACENCY
    // FINDING"). An earlier fix round substituted 6930 (a hex this port's
    // OWN then-inverted hexNeighbors considered adjacent to Boone at 7030)
    // instead of trusting the captured data -- flagged and reverted. Now
    // that hexNeighbors' parity is corrected (Stage 7 Task 9), 6931 is a
    // real adjacency of 7030 under the port's own table too (col 69, row 38
    // -> row 31 is a straight 7-hex move down the SAME column -- matching
    // combat.md's own "Radford's 7-hex move" citation exactly), so the
    // marquee move can finally target the actual captured hex.
    //
    // [RE orders.md: STATIC PIN (Stage 9, 2026-09-08), Headline 1/2] Radford's
    // real BULL1.UDT movePoints is 18. The 18->8 MP delta an earlier fixture
    // was chasing was never a movement measurement at all: it's a TURN-2
    // dump (one-hex move + a melee Attack charge at 7030 -- Grass, class 5/
    // formation 0, Attack column = 10 -- which alone accounts for the whole
    // 18-to-8 drop), taken AFTER Radford's real turn-1 approach already
    // happened; that turn-1 leg is invisible in the dump. The real turn-1
    // route is the 8-step Major Road 6938->6837->6836->...->6832->6831->6931,
    // each step costing the road row's Contig? value (2) = 16 <= 18 --
    // affordable on the real 18 MP, no override needed (orders.md "Corpus
    // check").
    //
    // Stage 10 Task 2b (pair refused as destination only, #15): the anchor road's three infantry-
    // occupied hexes (6837/6836/6834) now transit legally (the original's
    // own cap-2-only transit gate), so the move below resolves directly
    // against the real, untouched BULL1 turn-1 placement -- no isolation
    // needed anymore.
    {
        const BattleState beforeMove = st;
        const OrderResult m = executeMove(st, radford, 6931, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo);
        REQUIRE(m.ok);                            // [INV] the known-legal marquee move resolves
        REQUIRE(st.units[size_t(radford)].hexId == 6931);  // [INV] a resolved move lands the unit
        REQUIRE(st.units[size_t(radford)].mp == 2);  // [RE orders.md: STATIC PIN corpus check] 18 - 16
        assertStateInvariants(beforeMove, st);
    }
    {
        // Radford's unit is class 5 (Cavalry) in BULL1's data (SPREAD/UNITTYPE.TXT
        // id 1004, own re-derivation this pass -- re-verified against
        // combat.md's independent "Radford (class 5, weapon Range 0)" citation).
        // The attack path auto-changes a march-formation (0) unit to line (1)
        // before firing (Stage 6 pass 4, combat.cpp prepareAttackFormation),
        // charging the "Form" MP cost against whatever MP remains after the
        // move above. Deploying Radford to line (formation 1) upfront makes
        // that auto-change a no-op regardless of leftover MP, so this block
        // tests the attack MATH/invariants in isolation (the corpus intent,
        // not the auto-change's own affordability gate -- which orders_test/
        // combat_test cover directly). Radford's OWN real BULL1 value is 0
        // (march), not 1 -- this override stays a deliberate test-fixture
        // choice, not a claim about the scenario's own authored data.
        st.units[size_t(radford)].formation = 1;
        // [RE orders.md: STATIC PIN corpus check] 2 MP remain after the real
        // 16-MP road move; the melee Attack charge at 7030 (Grass, class 5/
        // formation 0) is 10 -- unaffordable in the original too, which
        // attacked on TURN 2 (pin Headline 1); topped up here to test the
        // attack MATH in isolation (a deliberate fixture, not a claim about
        // the original's turn structure).
        st.units[size_t(radford)].mp = 30;
        const int supplyBefore = st.units[size_t(radford)].supply;
        const BattleState beforeAtk = st;
        const AttackResult r =
            resolveAttack(st, radford, 7030, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, &undo);
        REQUIRE(r.ok);  // [INV] a legal attack must resolve
        assertAttackInvariants(beforeAtk, st, r, radford, 7030);  // full A-sweep incl. A2b (<=99) + A4 modal
        // KEPT grounded facts (not replayed magnitudes):
        CHECK(undo.empty());                                          // [RE resolveAttack] an attack clears undo
        CHECK(st.units[size_t(radford)].hexId == 6931);              // [RE resolveAttack] attacker stays put
        CHECK(st.units[size_t(radford)].supply == supplyBefore - 1);  // [RE 0048e740 48ed75..48ed95] flat -1 ammo
        CHECK(st.units[size_t(radford)].fired);                      // [RE resolveAttack] fired stamped
        CHECK(st.units[size_t(radford)].movedThisHalf);              // [RE resolveAttack]
    }
    tryFormation(confedOthers[0]);  // change-formation
    tryDigIn(confedOthers[1]);      // dig-in
    tryRest(confedOthers[2]);       // rest

    // ---- end Confederate half -> Union ----
    TurnController::endHalf(st, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, /*dayHalf=*/false);
    CHECK(st.currentSide == 1);  // [RE turn.h:83] half flips the side
    CHECK(st.turn == 1);         // [RE turn.h:84-87] the turn advances on the FIRST side's half, not the second's

    // ---- Turn 1, Union half ----
    tryMove(unionUnits[0]);
    tryFormation(unionUnits[0]);

    // ---- end Union half -> Turn 2 Confederate ----
    TurnController::endHalf(st, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, /*dayHalf=*/false);
    CHECK(st.currentSide == 0);  // [RE turn.h:83]
    CHECK(st.turn == 2);         // [RE turn.h:84-87] turn increments as side 0's half begins

    // fired/movedThisHalf reset for the ending-and-returning side at half-start.
    CHECK_FALSE(st.units[size_t(radford)].fired);          // [RE turn.h:88-94] resetUnitsForNewTurn clears fired
    CHECK_FALSE(st.units[size_t(radford)].movedThisHalf);  // [RE turn.h:88-94]

    // ---- Turn 2, Confederate half: another move ----
    tryMove(confedOthers[0]);

    // ---- close out turn 2 -> Turn 3 (a genuine 3-turn, both-sides run) ----
    TurnController::endHalf(st, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, /*dayHalf=*/false);  // -> Union
    TurnController::endHalf(st, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, /*dayHalf=*/false);  // -> Confederate, turn 3
    CHECK(st.currentSide == 0);  // [RE turn.h:83]
    CHECK(st.turn == 3);         // [RE turn.h:84-87]
}

}  // namespace

TEST_CASE("corpus: BULL1 scripted battle is DETERMINISTIC -- same seed+script -> byte-identical state "
          "(harness Tier 2, D1)",
          "[corpus]") {
    // D1: the determinism PROPERTY. Build BULL1 TWICE, run the IDENTICAL seeded
    // script on each, and assert the two resulting states are equal. There is
    // not one hardcoded number in this comparison -- the two runs are each
    // other's expected value (spec A5). If any RNG draw, order, or table read
    // diverged run-to-run, a == b fails. This is what a
    // regression harness SHOULD pin: reproducibility, not a frozen magnitude.
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");

    BattleState a = buildBattleState(set);
    BattleState b = buildBattleState(set);
    ScenarioMap mapA = set.map, mapB = set.map;  // each run's own live map: an attack may strip Abatis (#61)
    StdRng rngA(12345), rngB(12345);  // identical seed -> identical stream
    runBull1Script(a, unitTypes, weapons, tileInfo, terrFx, transFx, mapA, rngA);
    runBull1Script(b, unitTypes, weapons, tileInfo, terrFx, transFx, mapB, rngB);

    CHECK(a == b);  // [INV] complete state, including occupancy order
}

TEST_CASE("corpus: BULL1 scripted battle satisfies combat INVARIANTS after every order "
          "(harness Tier 2, D2)",
          "[corpus]") {
    // D2: the invariant SWEEP. Run the same script once, with the full A-sweep
    // after every resolved attack (A1 conservation, A2 bounds incl. the anti-
    // +9900 |firePowerDelta|<=99, A3 completeness, A4 modal) and the lighter
    // per-order invariant sweep after every move/dig-in/rest/formation. All
    // assertions live inside runBull1Script and are [INV]/[RE]-tagged; a green
    // run here means real BULL1 combat obeyed every logical invariant, with no
    // magnitude asserted anywhere.
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");

    BattleState st = buildBattleState(set);
    StdRng rng(12345);
    runBull1Script(st, unitTypes, weapons, tileInfo, terrFx, transFx, set.map, rng);
}

TEST_CASE("corpus: BULL1 seeded grind -- repeated attacks against one defender eventually break it "
          "via retreatCheck's own threshold (not the old stat9<2 escape hatch), stat9 never leaves "
          "[1,99] across the whole run (Stage 8 Task 3/W1-A, issue #16, "
          "combat_DrlRecomputeUnitMorale/combat_DrlRetreatCheck)",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- this
    // file's own GameDataPaths construction (below) always reads at that
    // level, so a partial iso/ (present but no CWG2DATA/ subfolder) SKIPs
    // cleanly here instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");

    BattleState st = buildBattleState(set);
    UndoStack undo;

    // The SAME marquee Radford (id 1013, real hex 6938) / Boone (real hex
    // 7030) pair runBull1Script above already exercises and validates as a
    // real, legal, adjacent-after-move attack (this file's own "6931
    // ADJACENCY FINDING" citation) -- reused here as the real corpus
    // attacker/defender for this grind, rather than a synthetic pair, so the
    // map/terrain/weapon-table/leader-table reads are all genuine BULL1 data.
    auto findByHex = [&](int hexId) {
        for (size_t i = 0; i < st.units.size(); ++i)
            if (st.units[i].hexId == hexId) return int(i);
        return -1;
    };
    const int radford = findByHex(6938);
    const int boone = findByHex(7030);
    REQUIRE(radford >= 0);  // [INV] fixture precondition
    REQUIRE(boone >= 0);    // [INV]

    // Stage 10 Task 2b (#15: pair refused as destination only) -- the real 16-MP road move resolves
    // directly against the untouched BULL1 placement, matching
    // runBull1Script's own citation above.
    const OrderResult moveResult =
        executeMove(st, radford, 6931, {unitTypes, weapons, set.map, tileInfo, terrFx, transFx}, &undo);
    REQUIRE(moveResult.ok);  // [INV] the known-legal marquee move (runBull1Script's own citation)
    st.units[size_t(radford)].formation = 1;  // isolates the attack math, matching runBull1Script's own rationale

    // CURRENT DERIVATION (Stage 9 ledger-10 consolidation): stat7/8/10/11
    // are maxed at 99 below (the `.UDT` domain ceiling) so routCheck's own
    // leader-derived breakPoint pre-checks clear PERMANENTLY (this file's
    // own citation further down has the routCheck trail), leaving
    // retreatCheck's attackNumber/stat9 threshold as the ONLY way this
    // fixture can break the defender -- calcAttackNumber reads `stat9`
    // (combat_morale_test.cpp's own sibling has the full RE trail), which
    // `refreshUnitMorale` drives down via real attrition. Boone's
    // leader-quality and weapon inputs are BOTH Boone's own real corpus
    // data, read automatically through `buildBattleState`/`refreshUnitMorale`
    // with no manual override needed: real `.LDR` id 2090's row (`u6=68`,
    // `u8=75` -- combat.h's own leaderInfluenceValue citation has the
    // slot->column mapping) and real WEAPON.TXT id 601 "Sharps 2 Trigger"'s
    // "Morale effect" column (`+1`). `u6=68` combined with the maxed org
    // stats lifts the weighted-stat average above retreatConstant's own
    // floor at the start; attritional decline still crosses that floor well
    // inside the loop's own 500-round bound (see `CHECK(attritionBrokeThe
    // Unit)` below for the observed crossing point, currently rounds 2-3).
    // This fixture's own real hex-7030 terrain contributes 0 to
    // refreshUnitMorale's own morale term (TerrFxRow::morale,
    // corpus-verified), unlike the synthetic +3 combat_morale_test.cpp
    // sibling test.
    //
    // HISTORY: these inputs were re-derived twice as the port replaced
    // stand-ins with real data -- Stage 8 W2-D swapped a `LeaderState::
    // health`-based override for Boone's real u6/u8 columns; W2-E swapped
    // a 0 weapon-term stub for the real Morale-effect column above. An
    // even earlier fixture (pre-Stage-8 W1-A) overrode stat7/stat8 outright
    // to work around a since-fixed calcAttackNumber bug (it read the
    // static stat8 rather than the attrition-tracking stat9). All three
    // generations are superseded by the derivation above; see git history
    // if the intermediate readings are ever needed.
    BattleUnit& defender = st.units[size_t(boone)];
    defender.stat7 = 99;
    defender.stat8 = 99;
    defender.stat10 = 99;
    defender.stat11 = 99;
    // RE-DERIVED (W1-A gap 3 fix round, spec-review correction): routCheck's
    // own 4:1 ratio is gated BEHIND its two FUN_004677a0-based pre-checks,
    // not a refinement layered after them -- a healthy stat7/8 (>= the
    // leader-derived breakPoint) escapes routCheck ENTIRELY regardless of
    // the ratio. Boone's own stat7/8=99 here always clears that breakpoint
    // (no-leader breakPoint is 30; with Boone's real u8=75 leader-quality
    // column it's round((200-75)*0.2-10)=15) -- so routCheck stands fast for
    // Boone throughout this entire grind, REGARDLESS of Radford's own men
    // count. Radford's real men (676) is restored (the earlier reduced-to-
    // 200 override was specifically to defeat routCheck's OLD, incorrectly-
    // permissive reading -- moot now that routCheck's own pre-checks protect
    // Boone directly).

    StdRng rng(777);
    bool stoodFastAtLeastOnce = false;
    bool attritionBrokeTheUnit = false;
    int lastStat9BeforeGate = 100;
    for (int i = 0; i < 500 && !attritionBrokeTheUnit; ++i) {
        // Fully heal/reset the attacker each round (matches combat_morale_
        // test.cpp's own direct-fixture sibling test's technique) so
        // casualties keep landing -- isolates the defender's OWN morale grind
        // from the attacker's own state; the attacker's real MP cost for this
        // hex/terrain triple was already established as affordable by the
        // marquee move+attack above, topped up here only to survive many
        // repeated rounds.
        st.units[size_t(radford)].men = st.units[size_t(radford)].origMen;
        st.units[size_t(radford)].hexId = 6931;
        st.units[size_t(radford)].mp = 30;
        st.units[size_t(radford)].fired = false;
        st.units[size_t(radford)].supply = 10;
        REQUIRE(defender.men > 0);  // defensive: should not happen (attrition, not annihilation)
        lastStat9BeforeGate = defender.stat9;

        const AttackResult r = resolveAttack(st, radford, 7030, {unitTypes, weapons, set.map, tileInfo, terrFx, transFx},
                                             rng, nullptr);
        REQUIRE(r.ok);
        // [INV] the whole point of this sweep: stat9 is a CLAMPED [1,99]
        // scalar at every single refresh, real corpus data included -- never
        // observed outside that range across the entire grind.
        CHECK(defender.stat9 >= 1);
        CHECK(defender.stat9 <= 99);
        if (r.defenderRetreated) {
            attritionBrokeTheUnit = true;
        } else {
            // `defenderDestroyed` here (casualties alone zeroing Boone,
            // bypassing retreatCheck entirely) would mean this fixture's
            // sizing was wrong for the mechanism this test targets.
            REQUIRE_FALSE(r.defenderDestroyed);
            stoodFastAtLeastOnce = true;
        }
    }
    CHECK(stoodFastAtLeastOnce);       // sudden-collapse shape: stood fast on earlier rounds
    // RE-DERIVED (W1-A gap-3 fix round, spec-review correction): routCheck's
    // own pre-checks (breakPoint = round((200-leaderRaw)*0.2-10) = 20 for
    // this fixture's leader-health=50 override) are cleared PERMANENTLY by
    // Boone's own stat7/8=99 (>= breakPoint, regardless of attrition -- those
    // stats are never touched by casualties) -- so routCheck stands fast for
    // Boone throughout this ENTIRE grind, and retreatCheck alone decides,
    // exactly as this test's own title says. The mutation tooth is
    // retreatCheck's own threshold compare (`attackNumber >= retreatConstant`)
    // and, transitively, the stat8->stat9 fix that makes attackNumber track
    // real attrition at all -- reverting either would leave attackNumber
    // permanently satisfied (stat8 is never touched by casualties), and
    // `attritionBrokeTheUnit` would stay false for all 500 rounds.
    CHECK(attritionBrokeTheUnit);
    // The trend was already well underway heading into the deciding attack,
    // not a coincidence of the very first refresh already being below
    // threshold.
    CHECK(lastStat9BeforeGate < 90);
    // RE-DERIVED (Stage 9 ledger-10 consolidation, T5 spec review, traced +
    // instrumented -- NOT a regression): the deciding round's own refresh
    // now crosses BELOW retreatConstant's own floor at rounds 2-3
    // (0-indexed), not the round 15 this citation previously recorded.
    // Cause: Stage 8 W3 added a per-attack defender stat7/stat8 decrement
    // (resolveAttack's defender applyDecrement call, landed AFTER this
    // citation's round-15 reading was taken) that feeds refreshUnitMorale's
    // own weighted average -- stat7 and stat8 together carry a combined
    // 50% weight there (0.25 each, this file's own weightedAvg citation) --
    // so stat9 now falls much faster per attack than when this test's
    // numbers were first derived. The claimed mechanism is UNCHANGED, only
    // the round moved: routCheck's own breakPoint pre-checks (Boone's
    // stat7/8=99 clearing permanently, this file's own citation above)
    // still never trip, so retreatCheck alone still decides, exactly as
    // this test's own title says -- the SAME real mechanism combat_morale_
    // test.cpp's own synthetic sibling test demonstrates in a fully
    // controlled fixture, confirmed here for a real BULL1 matchup with
    // REAL leader data (Boone's own u6=68/u8=75, .LDR id 2090) AND real
    // weapon data (id 601 "Sharps 2 Trigger", Morale effect=+1).
    CHECK(defender.stat9 < 72);
    CHECK(defender.stat9 > 2);
}

// --- Stage 9 Task 5: save/load anchor invariants ----------------------------
// Reuses the SAME real BULL1 Radford (attacker)/Boone (defender) matchup and
// stat7/8/10/11=99 override the seeded-grind test above uses to isolate
// routCheck (its own citation: those four stats clear Boone's breakpoint
// permanently, so only retreatCheck's own attackNumber/stat9 threshold can
// ever move the defender here). That test's own comment names rounds 2-3 as
// the observed crossing point for its OWN loop (Stage 9 ledger-10
// consolidation: Stage 8 W3's per-attack defender stat7/stat8 decrement is
// the confirmed cause, landed after that test's numbers were first taken --
// see that citation), which restores the attacker's real 676 men every
// round. Rather than depend on an exact round number here too, this fixture
// uses a DELIBERATELY WEAK, FIXED attacker `men` (50, not `origMen`'s 676)
// -- empirically verified stable (defender never retreats) across the
// K=3/N=6 = 6-attack window these two anchor tests need, which is all they
// require: continuation equality doesn't need "no retreat," just "whatever
// happens, happens identically in both branches" -- but a retreat also
// MOVES the defender off the hardcoded target hex, which would make a
// later attack in this fixture's own loop a legitimate rejection unrelated
// to determinism, so avoiding it entirely keeps the fixture simple.
namespace {

struct BullGrindFixture {
    GameDataPaths paths;
    ScenarioSet set;
    SpreadTable unitTypes, weapons;
    TileInfoTable tileInfo;
    TerrFxTable terrFx;
    TransFxTable transFx;
    BattleState state;
    UndoStack undo;
    int radford = -1, boone = -1;
};

BullGrindFixture buildBullGrindFixture(const fs::path& root) {
    BullGrindFixture f;
    f.paths = GameDataPaths{root / "CWG2DATA"};
    f.set = loadScenarioSet(f.paths, f.paths.scenarioDir() / "BULL1.NSC");
    f.unitTypes = loadSpreadTable(f.paths.spreadDir() / "UNITTYPE.TXT");
    f.weapons = loadSpreadTable(f.paths.spreadDir() / "WEAPON.TXT");
    f.tileInfo = loadTileInfo(f.paths.spreadDir() / "TILEINFO.TXT");
    f.terrFx = loadTerrFx(f.paths.spreadDir() / "TERRFX.TXT");
    f.transFx = loadTransFx(f.paths.spreadDir() / "TRANSFX.TXT");
    f.state = buildBattleState(f.set);

    for (size_t i = 0; i < f.state.units.size(); ++i) {
        if (f.state.units[i].hexId == 6938) f.radford = int(i);
        if (f.state.units[i].hexId == 7030) f.boone = int(i);
    }
    if (f.radford < 0 || f.boone < 0) return f;  // caller REQUIREs both >= 0

    // Stage 10 Task 2b (#15: pair refused as destination only) -- same real 16-MP road route as
    // runBull1Script's own marquee move, resolved directly against the
    // untouched placement.
    executeMove(f.state, f.radford, 6931, {f.unitTypes, f.weapons, f.set.map, f.tileInfo, f.terrFx, f.transFx}, &f.undo);
    f.state.units[size_t(f.radford)].formation = 1;

    BattleUnit& defender = f.state.units[size_t(f.boone)];
    defender.stat7 = 99;
    defender.stat8 = 99;
    defender.stat10 = 99;
    defender.stat11 = 99;
    return f;
}

// One attack's worth of the trajectory columns the T5 brief names: the
// defender's men/stat9, the attack's own defenderCasualties, and
// retreatCheck's own attackNumber band (recomputed straight off the
// just-mutated state, calcAttackNumberThresholds's own citation on why that
// reproduces the EXACT value resolveAttack's internal call used -- the SAME
// technique shell/attack_grind.cpp's GRIND line uses).
struct GrindSample {
    int men = 0;
    int stat9 = 0;
    int casualties = 0;
    double attackNumber = 0.0;
    bool operator==(const GrindSample&) const = default;
};

GrindSample runOneGrindAttack(BullGrindFixture& f, Rng& rng) {
    BattleUnit& attacker = f.state.units[size_t(f.radford)];
    // 50, not `origMen` (676) -- this block's own header citation on why a
    // weak, fixed attacker keeps the defender stable across the 6-attack
    // window both anchor tests need.
    attacker.men = 50;
    attacker.hexId = 6931;
    attacker.mp = 30;
    attacker.fired = false;
    attacker.supply = 10;
    // Stage 16 T5: melee defenders pay a supply point per exchange (48afd9); refilled like the
    // attacker's, so the defender never reaches 00464330's supply <= 0 band in the window.
    f.state.units[size_t(f.boone)].supply = 10;
    rules_test::passMeleeLadder(attacker);  // the defenders' volley wears it below rung 4's 25 otherwise
    const AttackResult r = resolveAttack(f.state, f.radford, 7030,
                                         {f.unitTypes, f.weapons, f.set.map, f.tileInfo, f.terrFx, f.transFx},
                                         rng, nullptr);
    REQUIRE(r.ok);  // [INV] defender never retreats/routs within N=6 (see this block's own header)
    const AttackNumberThresholds th = calcAttackNumberThresholds(
        f.state, f.boone, f.radford, f.unitTypes, f.weapons, f.terrFx, f.transFx, f.tileInfo, f.set.map);
    const BattleUnit& defender = f.state.units[size_t(f.boone)];
    return {defender.men, defender.stat9, r.defenderCasualties, th.attackNumber};
}

}  // namespace

TEST_CASE("save/load: continuation equality -- restoring rng+state via the REAL save format text "
          "continues the IDENTICAL future roll sequence a same-seed run continued straight through "
          "would have produced [INV][corpus]",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    BullGrindFixture f = buildBullGrindFixture(root);
    REQUIRE(f.radford >= 0);  // [INV] fixture precondition
    REQUIRE(f.boone >= 0);

    StdRng rng(777);
    for (int i = 0; i < 3; ++i) runOneGrindAttack(f, rng);  // attacks 1..K (K=3)

    // Snapshot via the REAL save format -- writeSaveText -> parseSaveText,
    // not object copying (Decision 5's own "serialize both mt19937 stream
    // states" -- this is the exact mechanism, not a proxy for it).
    SaveGame sg;
    sg.scenarioStem = "BULL1";
    sg.displayName = "GRINDPT";
    sg.state = f.state;
    sg.rngState = rng.serializeState();
    const std::string text = writeSaveText(sg);
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    REQUIRE(parsed.has_value());

    // Branch A: continue the ORIGINAL run (same state/rng objects), attacks
    // K+1..N (N=6).
    std::vector<GrindSample> continuedOriginal;
    for (int i = 0; i < 3; ++i) continuedOriginal.push_back(runOneGrindAttack(f, rng));

    // Branch B: restore from the PARSED SaveGame into a fresh state + a
    // FRESH StdRng (deliberately reseeded with a DIFFERENT literal than 777,
    // so a passing test can only mean deserializeState actually overrode the
    // seed, not that the seeds happened to coincide), attacks K+1..N.
    BullGrindFixture restored = f;      // reuse the same gamedata tables/indices
    restored.state = parsed->state;
    restored.state.scenarioLevel = f.state.scenarioLevel;  // a load-time fact restoreBattle copies
    restored.state.vpRules = f.state.vpRules;              // likewise
    for (size_t i = 0; i < restored.state.orgs.size(); ++i)  // likewise (Stage 40)
        restored.state.orgs[i].mintNameSuffix = f.state.orgs[i].mintNameSuffix;
    StdRng freshRng(24601);
    REQUIRE(freshRng.deserializeState(parsed->rngState));
    std::vector<GrindSample> continuedRestored;
    for (int i = 0; i < 3; ++i) continuedRestored.push_back(runOneGrindAttack(restored, freshRng));

    CHECK(f.state == restored.state);

    // Exact equality -- no band. Decision 5's determinism guarantee is
    // exactly what this proves; a tolerance band here would be the Stage 8
    // band-lesson violation the plan explicitly warns against.
    REQUIRE(continuedOriginal.size() == continuedRestored.size());
    for (size_t i = 0; i < continuedOriginal.size(); ++i) {
        INFO("attack " << (3 + i + 1));
        CHECK(continuedOriginal[i] == continuedRestored[i]);
    }
}

TEST_CASE("save/load: round-trip fixpoint on a real mid-battle BULL1 state (K=3 grind) [corpus]",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    BullGrindFixture f = buildBullGrindFixture(root);
    REQUIRE(f.radford >= 0);  // [INV] fixture precondition
    REQUIRE(f.boone >= 0);

    StdRng rng(777);
    for (int i = 0; i < 3; ++i) runOneGrindAttack(f, rng);

    SaveGame sg;
    sg.scenarioStem = "BULL1";
    sg.displayName = "GRINDPT";
    sg.state = f.state;
    sg.rngState = rng.serializeState();

    const std::string text1 = writeSaveText(sg);
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text1, &err);
    REQUIRE(parsed.has_value());
    CHECK(err.empty());

    const std::string text2 = writeSaveText(*parsed);
    CHECK(text1 == text2);  // [INV] the fixpoint tooth, real mid-battle data
}

TEST_CASE("corpus: a BULL1 save written by the pre-Stage-15 port (main @ 51635ef) loads seeded",
          "[corpus][stage15][save]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    // Written by main @ 51635ef's own save writer from a fresh BULL1 state in which leader 2's
    // health was set to 40 (the old 100 scale) and nothing else was changed.
    const fs::path file =
        fs::path(CWG2_REPO_ROOT) / "engine" / "tests" / "fixtures" / "bull1-v1-main-51635ef.sav";
    std::string err;
    const std::optional<SaveGame> save = loadSaveFile(file, &err);
    INFO(err);
    REQUIRE(save);
    CHECK(save->version == 1);
    CHECK(save->state.orgs.empty());
    const RestoredBattle restored =
        restoreBattle(*save, loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"),
                      loadTileInfo(paths.spreadDir() / "TILEINFO.TXT"));
    const BattleState& st = restored.model.state;
    CHECK(st.orgs.size() == 178);
    CHECK(st.leaders[2].health == 39);  // 99 - (100 - 40)
    CHECK(st.leaders[2].outOfAction);   // the old port replaced a leader at 40
    CHECK(st.leaders[2].id == 1002);
    CHECK(st.leaders[3].health == 99);  // saved 100: never hit
    CHECK_FALSE(st.leaders[3].outOfAction);
}

TEST_CASE("corpus: a BULL1 save holding a pre-Stage-15 leader replacement loads seeded",
          "[corpus][stage15][save]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    // Written by main @ 51635ef's own save writer from a fresh BULL1 state in which leader 2's
    // health was set to 40 and main's own selectAndReplaceLeader then replaced him, putting
    // leader 1 on state unit 14.
    const fs::path file =
        fs::path(CWG2_REPO_ROOT) / "engine" / "tests" / "fixtures" / "bull1-v1-main-51635ef-replaced.sav";
    std::string err;
    const std::optional<SaveGame> save = loadSaveFile(file, &err);
    INFO(err);
    REQUIRE(save);
    REQUIRE(save->version == 1);
    const RestoredBattle restored =
        restoreBattle(*save, loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"),
                      loadTileInfo(paths.spreadDir() / "TILEINFO.TXT"));
    const BattleState& st = restored.model.state;
    CHECK(st.leaders[2].health == 39);
    CHECK(st.leaders[2].outOfAction);  // replaced at 40 by the old port
    CHECK(st.units[14].leaderIdx == 1);
    CHECK_FALSE(st.leaders[1].outOfAction);
}

TEST_CASE("#56 corpus: commandingHqUnit at each scenario's own level= matches the static pin "
          "(re/notes/orders.md Stage 23)", "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    // level -> {partner, own org is the ancestor, no unit names the ancestor, pending partner}
    std::map<int, std::array<int, 4>> counts;
    size_t dropped = 0;
    for (const auto& e : listScenarios(paths).entries) {
        const ScenarioSet set = loadScenarioSet(paths, e.manifestPath);
        const BattleState st = buildBattleState(set);
        dropped += set.roster.units.size() - st.units.size() - st.pendingReinforcements.size();
        auto& c = counts[st.scenarioLevel];
        for (const auto* units : {&st.units, &st.pendingReinforcements})
            for (const BattleUnit& u : *units) {
                if (const BattleUnit* p = commandingHqUnit(st, u)) {
                    ++c[0];
                    if (p->arrivalTurn != 0) ++c[3];
                    continue;
                }
                const int id = st.orgs[size_t(u.orgIdx)].ancestorIds[st.scenarioLevel == 2 ? 0 : 1];
                const bool own = st.orgs[size_t(u.orgIdx)].id == id || (id == kNoneId && u.orgIdx == 0);
                ++c[own ? 1 : 2];
            }
    }
    CHECK(dropped == 0);  // the load-dropped port bound is never reached
    CHECK(counts == std::map<int, std::array<int, 4>>{{2, {9189, 693, 2068, 1278}}, {3, {2597, 152, 1244, 123}}});
}
