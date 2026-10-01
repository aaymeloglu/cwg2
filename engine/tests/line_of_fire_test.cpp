#include <catch2/catch_test_macros.hpp>

#include <string>

#include "combat_test_util.h"
#include "rules/attack_plan.h"
#include "rules/combat.h"
#include "rules/los.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
SpreadTable weaponsWithIndirect() {
    SpreadTable t = makeWeapons();  // 501 Range0, 502 Range1, 505 Range5 Indirect 0
    t.header.push_back("CanSee");
    t.header.push_back("Can't See");
    for (auto& r : t.rows) { r.push_back("0"); r.push_back("0"); }
    t.rows.push_back({"506", "5", "200", "200", "2", "8", "1", "30", "24", "18", "12", "6", "3", "100", "60"});
    return t;  // idx 3 = 506 howitzer-shaped
}
struct LofFixture {
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles;
    TransFxTable trans;
    BattleState state;
};
LofFixture lofFixture(int weaponIdx, int targetHex, bool tree) {
    LofFixture f;
    const std::string tileTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    // X-1: no TILEINFO Tree row -- LOS keys MapHex::u2; this TILEINFO only feeds terrain lookups.
    f.tiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
    const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "32768\t4\t1\t1\tTree\t\t\r\n";
    f.trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    if (tree) f.map.hexes[size_t(4 * 10 + 2)].u2 = 32768;  // hex 402: TRANSFX Tree key (P-9/X-1)
    BattleUnit gun;
    gun.side = 0; gun.hexId = 202; gun.unitTypeIdx = 4; gun.weaponIdx = weaponIdx;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    f.state.addUnit(gun);
    BattleUnit enemy = gun;
    enemy.side = 1; enemy.hexId = targetHex; enemy.unitTypeIdx = 0; enemy.weaponIdx = 0;
    f.state.addUnit(enemy);
    return f;
}
OrderResult eligible(const LofFixture& f, bool lineOfFire) {
    return attackEligibilityFrom(f.state, 0, 202, 5, f.state.units[1].hexId, makeUnitTypes(), weaponsWithIndirect(),
                                 f.map, f.tiles, makeUniformTerrFx(), f.trans, lineOfFire);
}
}  // namespace

TEST_CASE("Line of Fire matrix: preference x direct/indirect x adjacent/ranged", "[stage14][line-of-fire]") {
    {
        const auto f = lofFixture(/*505 direct*/ 2, 602, /*tree*/ true);
        CHECK(eligible(f, false).ok);
        const OrderResult r = eligible(f, true);
        CHECK_FALSE(r.ok);
        CHECK(r.beepOnly);           // 0xc: No_sir only (00490330 default)
        CHECK(r.reason.empty());     // and no message
    }
    CHECK(eligible(lofFixture(/*506 indirect*/ 3, 602, true), true).ok);   // never blocks indirect
    CHECK(eligible(lofFixture(2, 302, true), true).ok);                    // adjacent: distance < 2
    CHECK(eligible(lofFixture(/*501 melee, Range 0*/ 0, 302, true), true).ok);  // Range 0: guard keeps 0xc off
    CHECK(eligible(lofFixture(2, 602, false), true).ok);                   // clear line
    {
        // Rules default off: callers that omit the flag (headless grind, existing tests) never see 0xc.
        const auto f = lofFixture(2, 602, true);
        CHECK(attackEligibilityFrom(f.state, 0, 202, 5, 602, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles,
                                    makeUniformTerrFx(), f.trans).ok);
        CHECK(planAttack(f.state, 0, 602, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(),
                         f.trans).result.ok);
        CHECK_FALSE(AttackOptions{}.lineOfFire);
    }
    {
        // 0xc follows 0xb: an out-of-range target behind the tree keeps the reach text.
        const OrderResult r = eligible(lofFixture(2, 802, true), true);
        CHECK_FALSE(r.ok);
        CHECK_FALSE(r.beepOnly);
        CHECK(r.reason == "Sir, there is no chance of attacking that enemy at this range.");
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

TEST_CASE("resolveAttack honours AttackOptions::lineOfFire without mutating state", "[stage14][line-of-fire]") {
    auto f = lofFixture(2, 602, true);
    const BattleState before = f.state;
    FixedRng rng(0);
    AttackOptions opts;
    opts.lineOfFire = true;
    const AttackResult r = resolveAttack(f.state, 0, 602, makeUnitTypes(), weaponsWithIndirect(), makeUniformTerrFx(),
                                         f.trans, f.tiles, f.map, rng, nullptr, opts);
    CHECK_FALSE(r.ok);
    CHECK(r.beepOnly);
    CHECK(f.state == before);
    const auto plan = planAttack(f.state, 0, 602, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles,
                                 makeUniformTerrFx(), f.trans, /*lineOfFire=*/true);
    CHECK_FALSE(plan.result.ok);
}
