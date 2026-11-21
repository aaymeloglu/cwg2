#include <catch2/catch_test_macros.hpp>

#include <string>

#include "combat_test_util.h"
#include "rules/attack_plan.h"
#include "rules/combat.h"
#include "rules/los.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
struct LofFixture {
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles;
    TransFxTable trans;
    BattleState state;
};
LofFixture lofFixture(int weaponIdx, int targetHex, bool tree) {
    LofFixture f;
    // X-1: no TILEINFO Tree row -- LOS keys MapHex::u2; this TILEINFO only feeds terrain lookups.
    f.tiles = makeUniformTileInfo();
    f.trans = treeTransFx();
    if (tree) f.map.hexes[size_t(4 * 10 + 2)].u2 = 32768;  // hex 402: TRANSFX Tree key (P-9/X-1)
    BattleUnit gun;
    gun.side = 0; gun.hexId = 202; gun.unitTypeIdx = 4; gun.weaponIdx = weaponIdx;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    f.state.addUnit(gun);
    BattleUnit enemy = gun;
    enemy.side = 1; enemy.hexId = targetHex; enemy.unitTypeIdx = 0; enemy.weaponIdx = 0;
    f.state.addUnit(enemy);
    passMeleeLadder(f.state.units[0]);
    return f;
}
OrderResult eligible(const LofFixture& f, bool lineOfFire) {
    return attackEligibilityFrom(f.state, 0, 202, 5, f.state.units[1].hexId, makeUnitTypes(), weaponsWithIndirect(),
                                 f.map, f.tiles, makeUniformTerrFx(), f.trans,
                                 AttackEligibilityOptions{.lineOfFire = lineOfFire});
}
}  // namespace

TEST_CASE("Line of Fire matrix: preference x direct/indirect x adjacent/ranged", "[stage14][line-of-fire]") {
    {
        const auto f = lofFixture(/*505 direct*/ 2, 602, /*tree*/ true);
        CHECK(eligible(f, false).ok);
        const OrderResult r = eligible(f, true);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kLineOfFire);  // 0xc: No_sir only (00490330 default)
        CHECK(r.reason.empty());     // and no message
    }
    CHECK(eligible(lofFixture(/*506 indirect*/ 3, 602, true), true).ok);   // never blocks indirect
    CHECK(eligible(lofFixture(2, 302, true), true).ok);                    // adjacent: distance < 2
    CHECK(eligible(lofFixture(/*501 melee, Range 0*/ 0, 302, true), true).ok);  // Range 0: guard keeps 0xc off
    CHECK(eligible(lofFixture(2, 602, false), true).ok);                   // clear line
    {
        // Rules default off: callers that pass AttackEligibilityOptions{} (headless grind,
        // existing tests) never see 0xc.
        const auto f = lofFixture(2, 602, true);
        CHECK(attackEligibilityFrom(f.state, 0, 202, 5, 602, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles,
                                    makeUniformTerrFx(), f.trans, AttackEligibilityOptions{}).ok);
        CHECK(planAttack(f.state, 0, 602, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(),
                         f.trans, AttackEligibilityOptions{}).result.ok);
        CHECK_FALSE(AttackOptions{}.eligibility.lineOfFire);
    }
    {
        // 0xb (rung 4) precedes 0xc (rung 7): No_sir only.
        const OrderResult r = eligible(lofFixture(2, 802, true), true);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kOutOfReach);
        CHECK(r.reason.empty());
    }
}

TEST_CASE("attackRangeMark ports 00433150's per-hex marks", "[stage14][line-of-fire]") {
    const auto f = lofFixture(2, 602, true);
    CHECK(attackRangeMark(202, 602, 5, false, true, f.map, f.trans) == AttackRangeMark::kNone);
    CHECK(attackRangeMark(202, 602, 5, true, true, f.map, f.trans) == AttackRangeMark::kIndirectBlind);
    CHECK(attackRangeMark(202, 602, 5, false, false, f.map, f.trans) == AttackRangeMark::kVisible);
    CHECK(attackRangeMark(202, 802, 5, false, false, f.map, f.trans) == AttackRangeMark::kNone);  // out of range
    const auto clear = lofFixture(2, 602, false);
    CHECK(attackRangeMark(202, 602, 5, true, true, clear.map, clear.trans) == AttackRangeMark::kVisible);
}

TEST_CASE("resolveAttack honours AttackOptions::eligibility.lineOfFire without mutating state",
          "[stage14][line-of-fire]") {
    auto f = lofFixture(2, 602, true);
    const BattleState before = f.state;
    FixedRng rng(0);
    AttackOptions opts;
    opts.eligibility.lineOfFire = true;
    const AttackResult r = resolveAttack(f.state, 0, 602,
                                         {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                         rng, nullptr, opts);
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == AttackRefusal::kLineOfFire);
    CHECK(f.state == before);
    const auto plan = planAttack(f.state, 0, 602, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles,
                                 makeUniformTerrFx(), f.trans, AttackEligibilityOptions{.lineOfFire = true});
    CHECK_FALSE(plan.result.ok);
}
