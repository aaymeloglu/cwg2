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

namespace {

// Everything runAttackGrind needs beyond the BattleModel -- the SAME
// superset tables combat_harness_test.cpp's own Fixture uses (Stage 6/8
// precedent: promote shared synthetic scaffolding once it has a second
// consumer).
struct Fixture {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(6, 6);
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeUniformTerrFx();
    TransFxTable transFx = makeUniformTransFx();
};

// One synthetic on-board unit. `id` is the ROSTER id the test passes to
// runAttackGrind's own defenderRosterId/attackerRosterId params -- NOT a
// state.units index, matching the tool's whole "resolve by the id the owner
// sees" contract. stat7/8/9/10/11 default to 99 (combat_harness_test.cpp's
// own kHealthy* precedent: high enough that retreatCheck's own attackNumber
// clears its retreat threshold, so a fixture unit stands fast by default
// unless a test deliberately weakens one).
struct UnitSpec {
    int id;
    int side;
    int hexId;
    int men;
    int stat7 = 99, stat8 = 99, stat9 = 99, stat10 = 99, stat11 = 99;
};

// makeUnitTypes()'s own 9001 row (class 1, Infantry) + makeWeapons()'s own
// 501 row (melee, Range 0, Power 50) for every spec -- this file's tests
// never need a second class/weapon, unlike combat_harness_test.cpp's own
// broader matrix.
BattleModel buildGrindModel(const Fixture& fx, const std::vector<UnitSpec>& specs) {
    std::vector<UnitRecord> recs;
    for (const auto& s : specs) recs.push_back(makeUnit(s.id, s.side, s.hexId, 0, 9001, 5, s.men, s.men));
    ScenarioSet set = makeSet(recs, fx.unitTypes, fx.weapons);
    for (size_t i = 0; i < specs.size(); ++i) set.roster.units[i].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    set.map = fx.map;

    BattleModel model(std::move(set));
    for (size_t i = 0; i < specs.size(); ++i) {
        model.state.units[i].stat7 = specs[i].stat7;
        model.state.units[i].stat8 = specs[i].stat8;
        model.state.units[i].stat9 = specs[i].stat9;
        model.state.units[i].stat10 = specs[i].stat10;
        model.state.units[i].stat11 = specs[i].stat11;
        model.state.units[i].supply = 8;
    }
    return model;
}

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
    Fixture fx;
    // Both sides healthy/well-supplied (kHealthy-shaped stats) and the defender's own
    // men (50000) large enough that it never breaks -- isolates the "prints one line
    // per attack, men only ever goes down or holds" invariant from any early-stop path
    // (those get their own tests below). The attacker must stay legal for all five
    // attacks: a 500-man gun (weapon 505, Range 5, the ranged ladder) three hexes off,
    // under a leader whose u6 holds its refreshed stat9 up and whose u8 adds 0.396 to
    // its attack number, so 00464e50 (rung 6, > 1.1) passes every time.
    BattleModel model = buildGrindModel(fx, {
                                                 {/*id=*/9, /*side=*/0, /*hex=*/0, /*men=*/500},    // attacker
                                                 {/*id=*/38, /*side=*/1, /*hex=*/3, /*men=*/50000},  // defender
                                             });
    model.state.units[0].weaponIdx = 2;  // makeWeapons() row 505
    LeaderState leader;
    leader.u6 = leader.u7 = leader.u8 = 99;
    model.state.leaders.push_back(leader);
    model.state.units[0].leaderIdx = 0;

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
    Fixture fx;
    // A 2000-man melee attacker against 50000: after the first exchange's return fire its
    // stat9 is 66 (attack number 1.14) and it never reaches 4x the defender's strength,
    // so 00491260 rung 5 (00464e50) refuses the second attack: "so beat up", code 2.
    BattleModel model = buildGrindModel(fx, {
                                                 {/*id=*/9, /*side=*/0, /*hex=*/0, /*men=*/2000},   // attacker
                                                 {/*id=*/38, /*side=*/1, /*hex=*/1, /*men=*/50000},  // defender
                                             });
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

TEST_CASE("[INV] --grind-unit stops early and prints a summary the moment the defender breaks") {
    Fixture fx;
    // The attacker is healthy/strong (2000 men, full stats); the defender is
    // deliberately WEAK (stat7=stat8=1, 50 men) -- organizationStrength's
    // own f(x)=(x+(100-x)*0.25)*0.01 curve makes the attacker's own
    // strength ~1970 against the defender's own hex-support of ~3, an
    // overwhelming-force ratio (roster.cpp's own organizationStrength
    // citation) FAR past routCheck's 4:1 escape ratio -- routCheck itself
    // has NO Rng dependency (combat.h's own MoraleOutcome family, routCheck
    // signature), so this breaks deterministically on the very first
    // attack, independent of the attack's own RNG-driven casualty roll.
    BattleModel model = buildGrindModel(
        fx, {
                {/*id=*/9, /*side=*/0, /*hex=*/0, /*men=*/2000},
                {/*id=*/38, /*side=*/1, /*hex=*/1, /*men=*/50, /*stat7=*/1, /*stat8=*/1, /*stat9=*/1,
                 /*stat10=*/1, /*stat11=*/1},
            });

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
    Fixture fx;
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
    BattleModel model = buildGrindModel(fx, {
                                                 {/*id=*/9, /*side=*/0, /*hex=*/0, /*men=*/5000},
                                                 {/*id=*/38, /*side=*/1, /*hex=*/1, /*men=*/1},
                                             });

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
    Fixture fx;
    BattleModel model = buildGrindModel(fx, {
                                                 {/*id=*/9, /*side=*/0, /*hex=*/0, /*men=*/2000},
                                                 {/*id=*/38, /*side=*/1, /*hex=*/1, /*men=*/2000},
                                             });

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
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");

    const GrindRunResult result =
        runAttackGrind(std::move(model), unitTypes, weapons, terrFx, transFx, tileInfo,
                       GrindRequest{.defenderRosterId = defenderId, .attackerRosterId = std::nullopt, .attacks = 5,
                                    .seed = 1});
    REQUIRE(result.ok);

    const std::vector<std::string> grind = grindLinesOf(result);
    REQUIRE(grind.size() >= 2);  // enough real attacks to show a trajectory, even if it broke early

    std::set<int> stat9Seen;
    for (const std::string& line : grind) stat9Seen.insert(intAfter(defSegment(line), "stat9="));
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
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");

    const GrindRunResult result =
        runAttackGrind(std::move(model), unitTypes, weapons, terrFx, transFx, tileInfo,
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
}
