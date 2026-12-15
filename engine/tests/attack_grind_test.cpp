// Tests for main.cpp's --grind-unit dev harness (shell/attack_grind.h,
// Stage 8): a standing autonomous attack-grind driver with a per-attack
// trajectory printout. Shell-level [INV] tests below build the grind
// straight over PURE in-memory fixtures (combat_test_util.h's own
// makeUnitTypes/makeWeapons/makeUniform*, rules_test_util.h's own
// makeSet/makeUnit -- the SAME synthetic-fixture builders
// combat_harness_test.cpp already uses for resolveAttack itself) -- no disk
// I/O, matching attack_grind.h's own "runAttackGrind does no file I/O"
// citation. The corpus test at the bottom is the anti-flatline tooth this
// whole tool exists for: a REAL BULL1 unit's stat9 must actually move
// across repeated real attacks, not stay flat the way four gameplay-visible
// bugs this stage did (invisible to shard-review, obvious the moment
// anyone printed a trajectory).
#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <climits>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules_test_util.h"
#include "shell/attack_grind.h"

namespace fs = std::filesystem;
using namespace cwg2;
using namespace cwg2::rules_test;  // makeSet/makeUnit + makeUnitTypes/makeWeapons/makeUniform*
using cwg2::test::corpusDataRoot;
using cwg2::test::CorpusRuleTables;
using cwg2::test::loadCorpusRuleTables;

namespace {

// The integer following `key` in `segment`, up to the next non-digit -- a
// GRIND line's own "men=X/Y"/"stat9=N" sub-fields. REQUIREs the key is
// present (a missing field is itself a test failure, not a silent 0).
int intAfter(const std::string& segment, const std::string& key) {
    const size_t p = segment.find(key);
    REQUIRE(p != std::string::npos);
    size_t start = p + key.size();
    size_t end = start;
    while (end < segment.size() && (std::isdigit(static_cast<unsigned char>(segment[end])) || segment[end] == '-'))
        ++end;
    return std::stoi(segment.substr(start, end - start));
}

// The `|def=...|` slice of a GRIND line -- bounding intAfter's own search so
// the attacker's OWN men=/stat9= fields are never matched by mistake.
std::string defSegment(const std::string& line) {
    const size_t d = line.find("|def=");
    const size_t a = line.find("|att=");
    REQUIRE(d != std::string::npos);
    REQUIRE(a != std::string::npos);
    return line.substr(d, a - d);
}

std::vector<std::string> grindLinesOf(const GrindRunResult& r) {
    std::vector<std::string> out;
    for (const std::string& l : r.lines)
        if (l.rfind("GRIND|", 0) == 0) out.push_back(l);
    return out;
}

}  // namespace

TEST_CASE("[INV] --grind-unit runs N attacks against a synthetic fixture, printing N GRIND lines "
          "with monotonically non-increasing defender men") {
    CombatFixture fx;
    // Both sides healthy and the defender's own men (50000) large enough that it never
    // breaks -- isolates the "prints one line per attack, men only ever goes down or
    // holds" invariant from any early-stop path (those get their own tests below); the
    // gun stays legal for all five attacks (rangedGrindModel's citation).
    BattleModel model = rangedGrindModel(fx);

    const GrindRunResult result =
        runAttackGrind(std::move(model), fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo,
                       GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 5, .seed = 1});
    REQUIRE(result.ok);

    const std::vector<std::string> grind = grindLinesOf(result);
    REQUIRE(grind.size() == 5);

    int prevMen = INT_MAX;
    for (size_t i = 0; i < grind.size(); ++i) {
        CHECK(grind[i].find("|i=" + std::to_string(i + 1) + "|") != std::string::npos);
        const std::string seg = defSegment(grind[i]);
        const int men = intAfter(seg, "men=");
        CHECK(men <= prevMen);  // [INV] casualties only ever remove men, never add
        prevMen = men;
        CHECK(seg.find("outcome=none") != std::string::npos);  // sanity: this fixture never breaks
    }
    CHECK(prevMen < 50000);  // the attacks landed
    // MUTATION target: dropping the per-attack print (or printing fewer
    // lines than attacks actually ran) fails the size()==5 REQUIRE above.
    REQUIRE(result.lines.back().rfind("GRIND-SUMMARY|", 0) == 0);
    CHECK(result.lines.back().find("ran=5/5") != std::string::npos);
}

TEST_CASE("[INV] --grind-unit stops at a ladder refusal and prints it with its numeric code") {
    CombatFixture fx;
    // A 2000-man melee attacker against 50000: after the first exchange's return fire its
    // stat9 is 66 (attack number 1.14) and it never reaches 4x the defender's strength,
    // so 00491260 rung 5 (00464e50) refuses the second attack: "so beat up", code 2.
    BattleModel model =
        healthyCombatModel(fx, {{/*id=*/9, 0, /*hex=*/0, 9001, 501, /*men=*/2000},     // attacker
                                {/*id=*/38, 1, /*hex=*/1, 9001, 501, /*men=*/50000}});  // defender
    const GrindRunResult result =
        runAttackGrind(std::move(model), fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo,
                       GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 5, .seed = 1});
    REQUIRE(result.ok);
    const std::vector<std::string> grind = grindLinesOf(result);
    REQUIRE(grind.size() == 2);
    CHECK(grind[0].find("|i=1|def=") != std::string::npos);
    CHECK(grind[1].rfind("GRIND|i=2|REJECTED: ", 0) == 0);
    CHECK(grind[1].find("(code 2)") != std::string::npos);
    REQUIRE(result.lines.back().rfind("GRIND-SUMMARY|", 0) == 0);
    CHECK(result.lines.back().find("ran=2/5") != std::string::npos);
    CHECK(result.lines.back().find("attack rejected: ") != std::string::npos);
    CHECK(result.lines.back().find("(code 2)") != std::string::npos);
}

TEST_CASE("[#103] --grind-unit refreshes its attacker's stat9 before the first attack, standing in for the selection "
          "(#103: 0044a790 -> 0049d120 49d31b)", "[stage37]") {
    CombatFixture fx;
    // The attacker carries stat9 99 (attack number 1.6), but stat10 / stat11 1 refresh it to about 53
    // (0.85 below 1.2): only a refresh before the ladder makes 00491260 rung 5 refuse attack 1 (code 2).
    BattleModel model =
        healthyCombatModel(fx, {{/*id=*/9, 0, /*hex=*/0, 9001, 501, /*men=*/2000},     // attacker
                                {/*id=*/38, 1, /*hex=*/1, 9001, 501, /*men=*/50000}});  // defender
    model.state.units[0].stat10 = model.state.units[0].stat11 = 1;
    const GrindRunResult result =
        runAttackGrind(std::move(model), fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo,
                       GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 5, .seed = 1});
    REQUIRE(result.ok);
    const std::vector<std::string> grind = grindLinesOf(result);
    REQUIRE(grind.size() == 1);
    CHECK(grind[0].rfind("GRIND|i=1|REJECTED: ", 0) == 0);
    CHECK(grind[0].find("(code 2)") != std::string::npos);
}

TEST_CASE("[INV] --grind-unit stops early and prints a summary the moment the defender breaks") {
    CombatFixture fx;
    // The attacker is healthy/strong (2000 men, full stats); the defender is
    // deliberately WEAK (stat7=stat8=1, 50 men) -- organizationStrength's
    // own f(x)=(x+(100-x)*0.25)*0.01 curve makes the attacker's own
    // strength ~1970 against the defender's own hex-support of ~3, an
    // overwhelming-force ratio (roster.cpp's own organizationStrength
    // citation) FAR past routCheck's 4:1 escape ratio -- routCheck itself
    // has NO Rng dependency (combat.h's own MoraleOutcome family, routCheck
    // signature), so this breaks deterministically on the very first
    // attack, independent of the attack's own RNG-driven casualty roll.
    BattleModel model =
        healthyCombatModel(fx, {{/*id=*/9, 0, /*hex=*/0, 9001, 501, /*men=*/2000},
                                {/*id=*/38, 1, /*hex=*/1, 9001, 501, /*men=*/50}});
    BattleUnit& weak = model.state.units[1];
    weak.stat7 = weak.stat8 = weak.stat9 = weak.stat10 = weak.stat11 = 1;

    const GrindRunResult result =
        runAttackGrind(std::move(model), fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo,
                       GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 5, .seed = 1});
    REQUIRE(result.ok);

    const std::vector<std::string> grind = grindLinesOf(result);
    REQUIRE(grind.size() == 1);  // stopped after the FIRST attack, not all 5 requested
    CHECK(defSegment(grind[0]).find("outcome=none") == std::string::npos);  // the defender broke

    // MUTATION target: removing the early-stop `break` would instead run
    // all 5 attacks, failing the size()==1 REQUIRE above.
    REQUIRE(result.lines.back().rfind("GRIND-SUMMARY|", 0) == 0);
    CHECK(result.lines.back().find("ran=1/5") != std::string::npos);
    CHECK(result.lines.back().find("stopped=") != std::string::npos);
    CHECK(result.lines.back().find("mechanism=") != std::string::npos);
}

TEST_CASE("[INV] --grind-unit fix round: a defender wiped to 0 by plain CASUALTIES (no morale check "
          "ever ran) prints an honest 'no morale check ran' label, NOT a fabricated routCheck/"
          "retreatCheck attribution") {
    CombatFixture fx;
    // A 1-man defender with HEALTHY stats (99s) -- if a real morale check
    // somehow ran on it, healthy stats would almost certainly clear
    // retreatConstant and stand it fast (combat_harness_test.cpp's own
    // kHealthy* precedent). Against a massively larger attacker (5000 men,
    // also healthy), applyCasualtySeverity's own severity formula clamps to
    // its 0.5 cap (combat.cpp's own citation: overwhelming strengthAttacker/
    // strengthDefender ratio saturates `scale` at 3.0, firepower saturates
    // near its own 0x26ac clamp) -- round-half-away(1 man * 0.5 severity) ==
    // 1, wiping the defender's own single man to 0 in ONE hit, DIRECTLY via
    // resolveAttack's own men<=0 short-circuit --
    // this never reaches resolveMoraleOutcome, so routCheck/retreatCheck
    // never run at all. Reproduces the bug spec review caught: the prior
    // version blamed "via routCheck" on this exact case.
    BattleModel model = healthyCombatModel(fx, {{/*id=*/9, 0, /*hex=*/0, 9001, 501, /*men=*/5000},
                                                {/*id=*/38, 1, /*hex=*/1, 9001, 501, /*men=*/1}});
    standInLine(model.state.units[1]);  // an ordinary melee (not a 00463840 surprise target)

    const GrindRunResult result =
        runAttackGrind(std::move(model), fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo,
                       GrindRequest{.defenderRosterId = 38, .attackerRosterId = 9, .attacks = 5, .seed = 1});
    REQUIRE(result.ok);

    const std::vector<std::string> grind = grindLinesOf(result);
    REQUIRE(grind.size() == 1);  // wiped on the first attack
    const std::string seg = defSegment(grind[0]);
    CHECK(intAfter(seg, "men=") == 0);
    CHECK(seg.find("outcome=destroy") != std::string::npos);

    const std::string& summary = result.lines.back();
    REQUIRE(summary.rfind("GRIND-SUMMARY|", 0) == 0);
    CHECK(summary.find("destroyed by casualties -- no morale check ran") != std::string::npos);
    // MUTATION target: removing the kSurrenderDestroy gate (fix round) would
    // instead run the routCheck/retreatCheck attribution's attackNumber
    // compare against a unit at men=0 and print one of these two strings.
    CHECK(summary.find("via routCheck") == std::string::npos);
    CHECK(summary.find("retreatCheck-or-routCheck") == std::string::npos);
}

TEST_CASE("[INV] --grind-unit with an unknown defender roster id errors cleanly, naming real ids") {
    CombatFixture fx;
    BattleModel model = healthyCombatModel(fx, {{/*id=*/9, 0, /*hex=*/0, 9001, 501, /*men=*/2000},
                                                {/*id=*/38, 1, /*hex=*/1, 9001, 501, /*men=*/2000}});

    const GrindRunResult result =
        runAttackGrind(std::move(model), fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo,
                       GrindRequest{.defenderRosterId = 9999, .attackerRosterId = std::nullopt, .attacks = 5,
                                    .seed = 1});
    CHECK_FALSE(result.ok);
    CHECK(result.lines.empty());  // MUTATION target: a stray printed line on the error path
    CHECK(result.error.find("9999") != std::string::npos);
    // The suggestion list names a REAL id from the fixture, not a fabricated one.
    CHECK((result.error.find("9(") != std::string::npos || result.error.find("38(") != std::string::npos));
}

TEST_CASE("[corpus] --grind-unit grinds a real BULL1 unit for 5 attacks -- stat9 actually MOVES "
          "across real attacks (the anti-flatline tooth this tool exists for)",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};

    ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    // First on-board (placed, not a pending reinforcement) Confederate unit
    // in roster order -- real, not fabricated; whichever unit that happens
    // to be, --grind-attacker is left unset so the SAME "nearest living
    // enemy" resolution the real --grind-unit CLI would use also gets
    // exercised end to end here.
    int defenderId = -1;
    for (const UnitRecord& u : set.roster.units) {
        if (u.side == 0 && u.hexId != 99999 && u.arrivalTurn == 0) {
            defenderId = u.id;
            break;
        }
    }
    REQUIRE(defenderId >= 0);

    BattleModel model(std::move(set));
    const CorpusRuleTables tables = loadCorpusRuleTables(paths);

    const GrindRunResult result =
        runAttackGrind(std::move(model), tables.unitTypes, tables.weapons, tables.terrFx, tables.transFx,
                       tables.tileInfo,
                       GrindRequest{.defenderRosterId = defenderId, .attackerRosterId = std::nullopt, .attacks = 5,
                                    .seed = 1});
    REQUIRE(result.ok);

    const std::vector<std::string> grind = grindLinesOf(result);
    REQUIRE(grind.size() >= 2);  // enough real attacks to show a trajectory, even if it broke early

    std::set<int> stat9Seen;
    std::vector<int> stat9Trajectory;
    for (const std::string& line : grind) {
        stat9Seen.insert(intAfter(defSegment(line), "stat9="));
        stat9Trajectory.push_back(intAfter(defSegment(line), "stat9="));
    }
    // The exact trajectory at the Stage 16 T2b tip (the fixed roller; seed 1 for the firepower and
    // leader draws): re-baselined by the behaviour tasks that move it, never tuned. The attacker is a
    // short-range Specialist; #72's +0.05 on its leader roll lands a leader hit in attack 3, and #70's
    // defender terrain pair before the shot lowers every attack's casualties.
    // #67: the marching defender also takes 00463840's surprise multiplier at 48e202.
    CHECK(stat9Trajectory == std::vector<int>{63, 58, 53, 48, 44});
    // THE anti-flatline assertion: a real unit taking real repeated attacks
    // does not read the identical stat9 on every line -- this is exactly
    // the signal that was invisible to shard-review and obvious the moment
    // anyone printed the trajectory (team-lead's own citation).
    CHECK(stat9Seen.size() > 1);
}

TEST_CASE("[corpus] Stage 8 W3 ACCEPTANCE: HARDEE1's Hall's Bde (2021) breaks in a HANDFUL of "
          "attacks, not the pre-W3 ~29 -- the per-attack org/health decrement package's own "
          "headline fidelity fix, re/notes/combat.md's Stage 8 W3 section",
          "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};

    // HARDEE1 (the owner's own oracle-dyntrace scenario, re/extracted/
    // dyntrace-oracle-w3/): unit 2021 "Hall's Bde" (999 men, defender, hex
    // 6856) is the SAME unit the 5-real-attack oracle capture broke on its
    // 5th attack. Before this Stage 8 W3 package (the per-attack stat7/8
    // decrement was dead code -- combat.md's own "GAP CLOSED" framing), a
    // direct re-run of this EXACT grind against the pre-W3 tip (commit
    // e2e0016, verified by hand this pass, not asserted here to keep this
    // test independent of git history) broke Hall's Bde on attack 29 --
    // a ~6-10x-too-durable defender, the whole reason this package exists.
    // Post-package this grind breaks it at attack 3-5 depending on the exact
    // second-exchange gate reading (this file's own fix-round history: the
    // gate's real byte-derived polarity, combat.cpp's own secondExchangeFires
    // citation, moved the break from 5 to 3 when corrected from "fires only
    // when the defender breaks" to "fires unconditionally for this port,
    // since g_HthcfMode has no toggle to model") -- either lands comfortably
    // inside the bounded band below, which is the actual assertion.
    // `--grind-attacks 60` (well past either break point) with the SAME
    // seed=1 the CLI defaults to.
    ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "HARDEE1.NSC");
    BattleModel model(std::move(set));
    const CorpusRuleTables tables = loadCorpusRuleTables(paths);

    const GrindRunResult result =
        runAttackGrind(std::move(model), tables.unitTypes, tables.weapons, tables.terrFx, tables.transFx,
                       tables.tileInfo,
                       GrindRequest{.defenderRosterId = 2021, .attackerRosterId = std::nullopt, .attacks = 60,
                                    .seed = 1});
    REQUIRE(result.ok);

    const std::vector<std::string> grind = grindLinesOf(result);
    // Bounded band, not the exact recorded round (combat.md's own
    // component-2 numeric-closure open item means the precise break attack
    // can legitimately shift a little as the port's own severity-ratio
    // feed evolves) -- the oracle's own target is "~attack 5"; this asserts
    // the break lands well within a single-digit handful of attacks, and
    // FAR short of the pre-W3 ~29, without pinning an exact round.
    CHECK(grind.size() >= 3);   // did not break instantly (component magnitudes are real, not a hard kill)
    CHECK(grind.size() <= 10);  // broke in a handful of attacks, matching the oracle's own trajectory shape
    REQUIRE(result.lines.back().rfind("GRIND-SUMMARY|", 0) == 0);
    CHECK(result.lines.back().find("stopped=defender=") != std::string::npos);  // the DEFENDER broke, not the attacker

    // stat7/stat8 (org/health) actually moved across the run -- THE
    // decrement package's own direct evidence, distinct from stat9's
    // already-covered anti-flatline check (stat9 is a derived recompute;
    // stat7/8 are what this package writes directly).
    std::set<int> stat7Seen, stat8Seen;
    for (const std::string& line : grind) {
        const std::string def = defSegment(line);
        stat7Seen.insert(intAfter(def, "stat7="));
        stat8Seen.insert(intAfter(def, "stat8="));
    }
    CHECK(stat7Seen.size() > 1);
    CHECK(stat8Seen.size() > 1);

    // The exact trajectory (the fixed roller, term1 from stat9, seed 1): breaks on attack 3. T2c tip:
    // {69, 53}, {55, 29}, {39, 1}. T5 (0048aba0's exchange 1: defenders first, 00464330, the defender's
    // supply -1; with T2d's term5 for the defender's second and third assault): {69, 59}, {55, 37},
    // {39, 10}, attack 3 breaking on the interim post-volley morale check. T6 (00463f20 against the lifted
    // attacker, whose cell -1 is the zero cell): {69, 59}, {55, 37}, {41, 13}, {25, 1}, attack 4 breaking
    // on 00464330's pre-fire 1 (the found branch takes stat8 to the floor). T7 (one exchange, no
    // exchange-2 re-roll: each attack's decrements halve, as the oracle fit found): {76, 70}, {69, 58},
    // {62, 46}, {55, 33}, {46, 18}, breaking on attack 5. T8
    // re-check it (report, never tune); the handful band above is the acceptance bound.
    std::vector<std::pair<int, int>> trajectory;
    for (const std::string& line : grind)
        trajectory.emplace_back(intAfter(defSegment(line), "stat7="), intAfter(defSegment(line), "stat8="));
    CHECK(trajectory == std::vector<std::pair<int, int>>{{76, 70}, {69, 58}, {62, 46}, {55, 33}, {46, 18}});
}
