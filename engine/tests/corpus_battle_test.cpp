// Corpus test for the battle-rendering game-data layer (Stage 5). Same
// CWG2_DATA/SKIP convention as corpus_gamedata_test.cpp; later Stage 5 tasks
// append their own corpus cases to this file.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <set>

#include "battle/tile_set.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "rules/turn.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

fs::path dataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso";
}

}  // namespace

TEST_CASE("corpus: TILEINFO loads with the documented shape", "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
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
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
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
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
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
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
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
    for (const auto& e : list.entries) {
        INFO(e.manifestPath.string());
        try {
            const ScenarioSet set = loadScenarioSet(paths, e.manifestPath);
            const BattleState st = buildBattleState(set);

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
}

TEST_CASE("corpus: BULL1's supplyPool matches its own .SCF supply key exactly (10000/40000)",
         "[corpus]") {
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);
    // Stage 6 dyntrace 2026-07-12: a pristine-turn-1 read of
    // g_SupplyPoolConfederate/g_SupplyPoolUnion against real BULL1 gave
    // exactly these two values -- the explicit regression pin for the
    // corpus-wide loop above.
    CHECK(st.supplyPool == std::array<int, 2>{10000, 40000});
}

TEST_CASE("corpus: BULL1 scripted battle determinism -- move+attack+end-turn x2 halves, EXACT "
         "resulting state (Stage 6 Task 10 Commit E)",
         "[corpus]") {
    // A PORT-INTERNAL REPLAYABILITY ANCHOR for Tasks 11-15 (team-lead's own
    // framing, 2026-07-12 -- read this label precisely): a fixed order
    // sequence against real BULL1 data, seeded StdRng, asserted to an EXACT
    // resulting state -- any future change to rules/combat.cpp,
    // rules/turn.cpp, or the WEAPON.TXT/TERRFX.TXT column reads this test
    // exercises will fail loudly here first. Uses `rules::` directly (not
    // BattleScreen/BattleScreenInput) -- the UI layer's own job (Commit D)
    // is translating gestures into these same calls, already covered by
    // battle_screen_test.cpp; this test pins the RULES outcome itself.
    //
    // What this test IS: genuinely valuable regression-catching (fixed
    // seed in, stable state out) for Tasks 11-15's own future changes, and
    // the retreat/rout SHAPE + accumulator BOOKKEEPING it exercises are
    // real. (Historical note: before Task 15 F1 the return-fire exchange in
    // this seeded run landed a leader kill; F1's origMen->men fix weakens the
    // damaged defender's return fire enough that the roll no longer lands --
    // the leader-casualty WIRING still fires end to end, it just misses at
    // this seed now. See the re-record note below.)
    //
    // What this test is NOT: an oracle-verified-fidelity claim. The exact
    // CASUALTY MAGNITUDES asserted below flow through combat.md's own
    // "Task 15 fidelity backlog" items 1/2/3/6 -- the firePower/severity
    // gate conditions ported always-on (an explicit, flagged GUESS, not a
    // confirmed reading -- team-lead's own correction: swapping "assume
    // RNG-free" for "assume every gate fires" was the wrong lesson to draw
    // from the RNG-seam fix), the weaponTypeFlag PRIORITY polarity risk
    // (item 2 -- could invert the melee/long-range casualty multiplier),
    // the return-fire round's cover gate defaulting to Natural (same
    // un-widened-thread gap), and the elevation/defense-count data-source
    // gaps (both evaluate to their documented 1.0 no-op).
    // If a future pass resolves any of these, the numbers below WILL move
    // -- that is progress, not a regression, and this test's own comment
    // should be updated alongside whatever commit does it. Andy's Task 15
    // live oracle session is where the real shipped-game magnitude
    // comparison happens; this test does not substitute for that.
    const fs::path root = dataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    BattleState st = buildBattleState(set);
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");

    // The attacker: a Confederate unit at hex 68,34 whose own legalMoves
    // reaches 69,30 -- adjacent to Boone's Sharpshooters (id 2006, hex
    // 70,30), the SAME pair combat.md's own Dyntrace 2026-07-11 session
    // exercised live ("Radford's CavBde moved one hex and attacked Boone's
    // Sharpshooters"). Found this pass via a throwaway scratch scan (not
    // committed) rather than hand-guessed -- see the Commit D report for the
    // method.
    int attackerIdx = -1, defenderIdx = -1;
    for (size_t i = 0; i < st.units.size(); ++i) {
        if (st.units[i].hexId == 6834) attackerIdx = int(i);
        if (st.units[i].hexId == 7030) defenderIdx = int(i);
    }
    REQUIRE(attackerIdx >= 0);
    REQUIRE(defenderIdx >= 0);
    const int attackerMenBefore = st.units[size_t(attackerIdx)].men;
    const int defenderMenBefore = st.units[size_t(defenderIdx)].men;
    REQUIRE(attackerMenBefore > 0);
    REQUIRE(defenderMenBefore > 0);

    UndoStack undo;
    StdRng rng(12345);  // fixed seed -- the determinism gate's own point

    // Half 1 (Confederate, turn 1): move, then attack.
    const OrderResult moveResult =
        executeMove(st, attackerIdx, 6930, unitTypes, set.map, tileInfo, terrFx, transFx, &undo);
    REQUIRE(moveResult.ok);
    REQUIRE(st.units[size_t(attackerIdx)].hexId == 6930);

    const AttackResult attackResult =
        resolveAttack(st, attackerIdx, 7030, unitTypes, weapons, terrFx, transFx, tileInfo, set.map, rng, &undo);
    REQUIRE(attackResult.ok);
    CHECK(undo.empty());  // gameplay.md §5: attacks clear undo

    TurnController::endHalf(st, unitTypes);  // -> Union's half (currentSide=1)
    CHECK(st.currentSide == 1);
    CHECK(st.turn == 1);  // turn increments on the FIRST side's half starting, not the second's

    // Half 2 (Union, turn 1): no orders issued (hotseat -- Stage 7's AI
    // seat isn't implemented yet) -- just close it out, completing the
    // "x2 halves" cycle the plan's own Commit E brief asks for.
    TurnController::endHalf(st, unitTypes);  // -> back to Confederate, turn 2
    CHECK(st.currentSide == 0);
    CHECK(st.turn == 2);

    // EXACT resulting state -- RE-RECORDED for Stage 6 Task 15 Batch C (the
    // fabricated-weaponTypeFlag deletion, combat.md backlog item 2 / fix C1).
    // These are NEW magnitudes recorded from this test's own first green run
    // AFTER the fix (seed 12345, this exact attacker/defender pair and call
    // order), not hand-computed. They remain a PORT-INTERNAL replayability
    // anchor, NOT oracle-verified: the still-open combat items (firePower
    // always-on gates, elevation/defense sources -- combat.md's Task 15 backlog
    // 1/6, and the unported WEAPON.TXT range-accuracy array) mean the absolute
    // numbers still await the live oracle session (N1). A future INTENTIONAL
    // change updates these together with its own commit message.
    // attackerMenBefore=2620, defenderMenBefore=117 (recorded starting
    // strengths, for whoever re-derives by hand later).
    //
    // Which Batch C fix moved them, and which did NOT (verified via a throwaway
    // diagnostic this task):
    //  * C1 (driver): Boone's own weapon reads Range=1, so on the RETURN-FIRE
    //    round -- where Boone is the "attacker" fed to attackSeverity -- the
    //    deleted `weaponTypeFlag==1 -> *1.25` had been inflating the attacker's
    //    return-fire casualties. Removing it drops them by exactly that factor
    //    (713 -> 571; 713/571 = 1.249), so attacker men rises 1907 -> 2049.
    //    Radford (the forward attacker) reads Range=0, so the forward round's
    //    weaponTypeFlag was already 0 -- C1 leaves the defender's own casualties
    //    (72) untouched, as a pure-melee forward attack should.
    //  * C2 (no effect here): Boone is NOT dug in in the loaded BULL1 state
    //    (roster +0xd0 == 0 at battle start for this unit), so the new
    //    Prepared-cover eligibility never fires -- forward and return cover both
    //    stay Natural exactly as before.
    //  * C3 (no effect here): Boone (Range=1, reach 1) ends up hex-distance 1
    //    from Radford, i.e. inside her own reach, so the return-fire round runs
    //    (attacker casualties stay nonzero).
    //
    // RE-RECORDED AGAIN for the Stage 6 playtest bug-8a fix (routCheck is now a
    // no-op; combat.md Task 15 backlog). Before the fix, routCheck routed EVERY
    // attacked defender, so Boone ROUTED and MOVED to an adjacent hex; her
    // return fire then came from that rout hex. Now routCheck defers to
    // retreatCheck, which -- on Boone's real BULL1 org stats -- has her STAND
    // FAST at 7030, so her return fire comes from her own hex instead. Same
    // forward-round outcome (defender still 72 men, both units still at their
    // hexes), but the attacker's return-fire casualties shift 571 -> 555:
    //   attacker men 2049 -> 2065, killed[0] 190 -> 185, wounded[0] 381 -> 370.
    // The bug-11 findRetreatHex away-ordering does NOT move these -- Boone no
    // longer calls findRetreatHex at all (she stands), verified by an identical
    // run with only bug-8a applied. Recorded from this test's own first green
    // run after both fixes (seed 12345), not hand-computed. Totals stay self-
    // consistent: 185+370 = 555 = 2620-2065.
    CHECK(st.units[size_t(attackerIdx)].hexId == 6930);
    CHECK(st.units[size_t(attackerIdx)].men == 2065);  // this attacker's weapon Range != 1 ->
                                                        // resolveAttack's own return-fire round ran
    CHECK(st.units[size_t(defenderIdx)].men == 72);
    CHECK(st.units[size_t(attackerIdx)].supply == 7);  // CR 0xd's flat -1, starting supply 8
    CHECK(st.units[size_t(attackerIdx)].fired == false);  // fired/movedThisHalf reset at half-start
    CHECK(st.units[size_t(attackerIdx)].movedThisHalf == false);
    // Set-2 (per-side battle totals, the live g_BattlePendingLossesBySide/
    // WoundedBySide pair): Confederate (the attacker's own side, from the
    // return-fire round) and Union (the defender's side) both non-zero.
    CHECK(st.losses.killed == std::array<int, 2>{185, 15});
    CHECK(st.losses.wounded == std::array<int, 2>{370, 30});
    CHECK(st.losses.eliminated == std::array<int, 2>{0, 0});     // neither unit was destroyed this attack
    CHECK(st.losses.leadersKilled == std::array<int, 2>{0, 0});  // the weaker return fire does not land the
                                                                  // attacker's-commander death roll
    CHECK(st.losses.leadersWounded == std::array<int, 2>{0, 0});
}
