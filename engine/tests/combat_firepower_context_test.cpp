#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "combat_test_util.h"
#include "rules_test_util.h"
#include "rules/combat.h"
#include "rules/rng.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
BattleState coverState(int typeId = 9001, int weaponId = 501, int formation = 0) {
    const SpreadTable types = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, typeId, 5, 100, 100, formation),
                               makeUnit(2000, 1, 1, 0, 9002, 5, 100, 100)}, types, weapons);
    set.roster.units[0].weaponId = weaponId;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, types, weapons);
    BattleState state = buildBattleState(set);
    state.units[0].supply = 8;
    state.units[0].dugIn = true;
    return state;
}

TerrFxTable coverTerrainFor(int unitClass, int prepared, int natural) {
    const auto row = [&](int formation) {
        return "1\tGrass\t" + std::to_string(unitClass) + "\t" + std::to_string(formation) +
               "\tGrass\t0\t1\t3\t0\t3\t0\t1\t" + std::to_string(prepared) + "\t" +
               std::to_string(natural) + "\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    };
    const std::string tsv = kTerrFxHeader + row(0) + row(1);
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

double coverFirepower(const BattleState& state, const TerrFxTable& terrain, FirePowerContext context,
                      const SpreadTable& weapons = makeWeapons()) {
    return firePowerDeterministic(state, 0, 1, makeUnitTypes(), weapons, terrain, makeUniformTransFx(),
                                  makeUniformTileInfo(), makeUniformMap(3, 3), context, 0);
}
}  // namespace

TEST_CASE("Both firepower formulas use the shooter's height and weapon range", "[elevation68]") {
    for (const int weapon : {501, 502, 505}) {
        const auto state = coverState(9001, weapon);
        auto map = makeUniformMap(3, 3);
        for (const auto formula : {FirePowerFormula::kForward, FirePowerFormula::kHandToHand}) {
            CAPTURE(weapon, formula);
            FirePowerContext context;
            context.formula = formula;
            const auto power = [&](int shooter, int target) {
                hexAt(map, state.units[0].hexId)->elevGrid = shooter;
                hexAt(map, state.units[1].hexId)->elevGrid = target;
                return firePowerDeterministic(state, 0, 1, makeUnitTypes(), makeWeapons(), makeUniformTerrFx(),
                                              makeUniformTransFx(), makeUniformTileInfo(), map, context, 0);
            };
            const double level = power(5, 5);
            REQUIRE(level > 0);
            CHECK(power(7, 5) == Catch::Approx(level * (weapon == 505 ? 1.2 : 1.4)));
            CHECK(power(5, 7) == Catch::Approx(level * (weapon == 505 ? 0.8 : 0.6)));
        }
    }
}

TEST_CASE("firepower cover modes select prepared or natural for dug-in shooter") {
    const SpreadTable types = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 100, 100),
                               makeUnit(2000, 1, 1, 0, 9002, 5, 100, 100)}, types, weapons);
    for (auto& unit : set.roster.units) unit.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, types, weapons);
    BattleState state = buildBattleState(set);
    state.units[0].supply = 8;
    state.units[0].dugIn = true;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TerrFxTable terrain = makeUniformTerrFx();
    const TransFxTable trans = makeUniformTransFx();
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
    const double prepared = firePowerDeterministic(state, 0, 1, types, weapons, terrain, trans, tiles, map, context, 0);
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    const double natural = firePowerDeterministic(state, 0, 1, types, weapons, terrain, trans, tiles, map, context, 0);
    CHECK(prepared == Catch::Approx(7.056));  // 6 * 2.1 * .5 * (1 + 6 * .02)
    CHECK(natural == Catch::Approx(6.552));   // 6 * 2.1 * .5 * (1 + 2 * .02)
}

TEST_CASE("firepower cover rear state selects natural without forward rear effects") {
    const BattleState state = coverState();
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
    context.coverRearState = true;
    CHECK(coverFirepower(state, makeUniformTerrFx(), context) == Catch::Approx(6.552));
}

TEST_CASE("firepower mode one uses no cover for Range one and long range") {
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    CHECK(coverFirepower(coverState(9001, 502), makeUniformTerrFx(), context) == Catch::Approx(6.3));
    // Range 5: strength round(6/9)=1; distance-one weapon column=24.
    CHECK(coverFirepower(coverState(9001, 505), makeUniformTerrFx(), context) == Catch::Approx(50.4));
}

TEST_CASE("firepower mode one skips cover for class three even at Range zero") {
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    CHECK(coverFirepower(coverState(9008), coverTerrainFor(3, 6, 2), context) == Catch::Approx(6.3));
}

TEST_CASE("firepower unresolved terrain contributes zero cover") {
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
    CHECK(coverFirepower(coverState(9008), makeUniformTerrFx(), context) == Catch::Approx(6.3));
}

TEST_CASE("cavalry cover selector uses opponent dug-in state independently") {
    BattleState state = coverState(9005);
    const TerrFxTable terrain = coverTerrainFor(5, 0, 2);
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    state.units[1].dugIn = true;
    CHECK(coverFirepower(state, terrain, context) == Catch::Approx(8.5176));  // 6.552 * 1.3
    state.units[1].dugIn = false;
    CHECK(coverFirepower(state, terrain, context) == Catch::Approx(4.5864));  // 6.552 * .7

    // The main mode-1 cover term is Natural(2): 6 * 2.1 * .5 * 1.04 = 6.552.
    // Prepared(0) is selected for cavalry by the opponent alone, yielding
    // clamp(1.2 - (0*50 - 50)*.1, .7, 1.3) = 1.3 even when the SHOOTER is
    // undug. Natural(2) instead clamps 1.2 - (2*50 - 50)*.1 to .7.
    state.units[0].dugIn = false;
    state.units[1].dugIn = true;
    CHECK(coverFirepower(state, terrain, context) == Catch::Approx(8.5176));  // 6.552 * 1.3
    state.units[1].dugIn = false;
    CHECK(coverFirepower(state, terrain, context) == Catch::Approx(4.5864));  // 6.552 * .7

    state.units[1].dugIn = true;
    context.coverRearState = true;
    CHECK(coverFirepower(state, terrain, context) == Catch::Approx(4.5864));
}

TEST_CASE("cavalry adjustment is absent in mode zero, formation one, and HandtoHand") {
    const TerrFxTable terrain = coverTerrainFor(5, 0, 2);
    BattleState state = coverState(9005);
    state.units[1].dugIn = true;
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
    CHECK(coverFirepower(state, terrain, context) == Catch::Approx(6.3));
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    CHECK(coverFirepower(coverState(9005, 501, 1), terrain, context) == Catch::Approx(5.46));
    context.formula = FirePowerFormula::kHandToHand;
    context.scaleDownFlag = true;  // legacyScaleDownFlag: a Range-0 victim
    CHECK(coverFirepower(state, terrain, context) == Catch::Approx(6.552));
}

TEST_CASE("HandtoHand fixes cover mode one regardless of supplied context mode") {
    FirePowerContext context;
    context.formula = FirePowerFormula::kHandToHand;
    context.scaleDownFlag = true;  // legacyScaleDownFlag: a Range-0 victim
    context.coverMode = FirePowerCoverMode::kPreparedOrNatural;
    // HandtoHand's existing class-1/formation-0 melee gate multiplies by 1/3.
    CHECK(coverFirepower(coverState(), makeUniformTerrFx(), context) == Catch::Approx(2.184));
}

TEST_CASE("the scale-down block needs the shooter in formation 0, in both formulas (465699, 4656c0; #456)",
          "[fire-terms][duel456]") {
    // Class-1 shooter: x1/3 under the flag; with the Range-5 weapon 505 also x0.1. Each factor tests the
    // shooter's live formation, so a line shooter keeps its full fire under the flag.
    for (const FirePowerFormula formula : {FirePowerFormula::kForward, FirePowerFormula::kHandToHand}) {
        for (const int weapon : {501, 505}) {
            CAPTURE(int(formula), weapon);
            const double expected = weapon == 505 ? 0.1 / 3.0 : 1.0 / 3.0;
            for (const int formation : {0, 1}) {
                CAPTURE(formation);
                const BattleState state = coverState(9001, weapon, formation);
                FirePowerContext context;
                context.formula = formula;
                const double plain = coverFirepower(state, makeUniformTerrFx(), context);
                context.scaleDownFlag = true;
                const double flagged = coverFirepower(state, makeUniformTerrFx(), context);
                REQUIRE(plain > 0.0);
                CHECK(flagged / plain == Catch::Approx(formation == 0 ? expected : 1.0));
            }
        }
    }
}

TEST_CASE("live firepower mode one rounds after one formula RNG draw") {
    const BattleState state = coverState();
    ScriptedRng rng({20});  // the noise term's rand() % 40 draw
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    const int firePower = attackFirePowerTotal(state, 0, 1, makeUnitTypes(), makeWeapons(), makeUniformTerrFx(),
                                               makeUniformTransFx(), makeUniformTileInfo(), makeUniformMap(3, 3),
                                               rng, context, 0);
    CHECK(firePower == 7);  // round(6 * 2.1 * .5 * 1.04 * 1.0)
    CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 39}});
}

TEST_CASE("live firepower rounds at the 9900 upper cap boundary") {
    BattleState state = coverState();
    ScriptedRng rng({20});
    FirePowerContext context;
    context.coverMode = FirePowerCoverMode::kNaturalForMelee;
    const auto live = [&](int men) {
        state.units[0].men = men;
        state.units[0].origMen = men;
        return attackFirePowerTotal(state, 0, 1, makeUnitTypes(), makeWeapons(), makeUniformTerrFx(),
                                    makeUniformTransFx(), makeUniformTileInfo(), makeUniformMap(3, 3), rng,
                                    context, 0);
    };
    // Strengths round to 9065 and 9067. Multiply by 1.04 * .5 * 2.1:
    // 9898.98 -> 9899; 9901.164 -> 9901, capped to 9900.
    CHECK(live(145040) == 9899);
    CHECK(live(145072) == 9900);
    CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 39}, {0, 39}});
}
