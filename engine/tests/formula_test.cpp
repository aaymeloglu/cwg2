// Tests for rules/formula.h (Stage 6 Task 9): the FORMULA.C firepower/
// casualty/surrender/leader-death/morale math, instruction-verified against
// BOTH the Combat.c-side and DRL-twin constant pools (formula.h's own
// per-constant citations). Every arithmetic vector below is worked BY HAND
// in its own comment against formula.h's documented op-order, cross-checked
// with a scratch Python re-implementation of the same arithmetic before
// being pasted here (avoiding a hand-arithmetic transcription error hiding
// a real bug) -- the expected values are not independently re-derived by
// this file, they ARE the specification.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "gamedata/game_set.h"
#include "gamedata/map.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/formula.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnitWithStats;

namespace {

// A BattleUnit with the five stat-cluster fields and `men` set directly --
// bypasses buildBattleState/UnitRecord entirely (this file tests pure
// formula math, not the roster-column-mapping Task 5 already covers) so
// every hand-computed vector's inputs are visible in one place.
BattleUnit makeStatUnit(int stat7, int stat8, int stat9, int stat10, int stat11, int men) {
    BattleUnit u;
    u.stat7 = stat7;
    u.stat8 = stat8;
    u.stat9 = stat9;
    u.stat10 = stat10;
    u.stat11 = stat11;
    u.men = men;
    u.origMen = men;
    return u;
}

}  // namespace

// ---- effectiveMen ----

TEST_CASE("effectiveMen: (health*strength)/100, floored to 1 when strength>0") {
    CHECK(effectiveMen(80, 100) == 80);       // 8000/100 = 80, no flooring needed
    CHECK(effectiveMen(1, 1) == 1);           // 1/100 = 0, floored to 1 (strength>0)
    CHECK(effectiveMen(0, 100) == 1);         // 0/100 = 0, floored to 1 (strength>0)
    CHECK(effectiveMen(80, 0) == 0);          // strength<=0: no flooring, stays 0
}

// ---- myRandomPercent: combat_MyRandom's 10-entry noise table, indexed via
// the truncating (roll*10)/32768 idiom, NOT genuine rounding ----

TEST_CASE("myRandomPercent indexes the {80,90,90,100,100,100,100,110,110,120} table by truncating scale") {
    // idx = (0*10)/32768 = 0 -> table[0] = 80
    FixedRng r0(0);
    CHECK(myRandomPercent(r0) == 80);
    // idx = (16384*10)/32768 = 163840/32768 = 5 exactly -> table[5] = 100
    FixedRng r5(16384);
    CHECK(myRandomPercent(r5) == 100);
    // idx = (32767*10)/32768 = 327670/32768 = 9.9997... truncates to 9 -> table[9] = 120
    // (the truncation-direction case: a real round() would give 10, out of range)
    FixedRng r9(32767);
    CHECK(myRandomPercent(r9) == 120);
}

// ---- coverForCasualty/coverForFirepower: TERRFX.TXT's Prepared/Natural
// columns, each function's OWN selection condition (Task 9 fix round: an
// earlier pass collapsed both to a bare `unit.dugIn` test -- wrong, see
// formula.h's own citation on both functions) ----

namespace {

// Shared cover-lookup fixture: Grass(id 1) class 1 formation 0 (Column) has
// Prepared=0/Natural=-1; formation 1 (Line) has Prepared=2/Natural=0
// (terrfx_test.cpp's own kMini fixture, reused for the real shipped column
// order/spacing).
struct CoverFixture {
    TerrFxTable terrFx;
    TransFxTable transFx;
    TileInfoTable tileInfo;
    SpreadTable unitTypes;
    ScenarioMap map;

    CoverFixture() {
        const std::string kTerrFx =
            " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
            "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
            "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
            "1\tGrass\t1\t0\tInfantry, Column\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tInfantry, Column\r\n"
            "1\tGrass\t1\t1\tInfantry, Line\t0\t4\t4\t7\t3\t1\t1\t2\t0\t2\t1\t0\t2\t0\t-5\t-5\t-7\t-7\t1\t2\t4\t7\tGrass\tInfantry, Line\r\n";
        terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(kTerrFx.data()), kTerrFx.size(), "TERRFX.TXT");

        const std::string kTransFx = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
                                     "1\t1\t0\t0\tGrass\t\t\"(Base terrain)\"\r\n";
        transFx =
            parseTransFx(reinterpret_cast<const uint8_t*>(kTransFx.data()), kTransFx.size(), "TRANSFX.TXT");

        const std::string kTileInfo =
            "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
            "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
            "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
        tileInfo = parseTileInfo(reinterpret_cast<const uint8_t*>(kTileInfo.data()), kTileInfo.size(),
                                 "TILEINFO.TXT");

        unitTypes.header = {"ID", "Class"};
        unitTypes.rows = {{"9001", "1"}};

        map.info.xsize = 1;
        map.info.ysize = 1;
        MapHex hex;
        hex.hexId = 0;
        hex.tileId = 1;
        hex.list3 = {99999, 99999, 99999, 99999};
        map.hexes = {hex};
    }

    BattleUnit unit() const {
        BattleUnit u = makeStatUnit(0, 0, 0, 0, 0, 0);
        u.hexId = 0;
        u.unitTypeIdx = 0;
        u.formation = 0;  // -> Column row -> Natural=-1, Prepared=0
        u.dugIn = true;   // dug in throughout -- these tests isolate the
                          // OTHER half of each gate (param_3/combatType,
                          // rearAttack), not the dugIn leg itself (already
                          // covered structurally by both gates sharing it)
        return u;
    }
};

}  // namespace

TEST_CASE("coverForCasualty: Natural on return-fire/combatType==10, Prepared only when both clear") {
    CoverFixture fx;
    BattleUnit u = fx.unit();  // dugIn=true, formation=0 -> Prepared=0, Natural=-1

    // Defender being shot, combatType!=10, dugIn -- the ONLY Prepared case.
    CHECK(coverForCasualty(u, /*defenderIsBeingShot=*/true, /*combatType=*/1, fx.unitTypes, fx.map,
                          fx.tileInfo, fx.terrFx, fx.transFx) == 0);
    // Attacker taking RETURN FIRE (defenderIsBeingShot=false) -- Natural
    // even though dug in and combatType!=10 (the case an earlier pass of
    // this port got wrong: it ignored `defenderIsBeingShot` entirely).
    CHECK(coverForCasualty(u, /*defenderIsBeingShot=*/false, /*combatType=*/1, fx.unitTypes, fx.map,
                          fx.tileInfo, fx.terrFx, fx.transFx) == -1);
    // Defender being shot but combatType==10 -- Natural despite dug in.
    CHECK(coverForCasualty(u, /*defenderIsBeingShot=*/true, /*combatType=*/10, fx.unitTypes, fx.map,
                          fx.tileInfo, fx.terrFx, fx.transFx) == -1);
    // Defender being shot, combatType!=10, but NOT dug in -- Natural.
    BattleUnit notDugIn = u;
    notDugIn.dugIn = false;
    CHECK(coverForCasualty(notDugIn, /*defenderIsBeingShot=*/true, /*combatType=*/1, fx.unitTypes, fx.map,
                          fx.tileInfo, fx.terrFx, fx.transFx) == -1);
}

TEST_CASE("coverForFirepower: Prepared only when dugIn AND not a rear attack") {
    CoverFixture fx;
    BattleUnit u = fx.unit();  // dugIn=true, formation=0 -> Prepared=0, Natural=-1

    // Not a rear attack, dug in -- the ONLY Prepared case.
    CHECK(coverForFirepower(u, /*rearAttack=*/false, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                            fx.transFx) == 0);
    // A REAR ATTACK strips Prepared cover even though the unit is dug in
    // (the case an earlier pass of this port got wrong: it ignored
    // rear-attack context entirely).
    CHECK(coverForFirepower(u, /*rearAttack=*/true, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                            fx.transFx) == -1);
    // Not a rear attack, but not dug in -- Natural.
    BattleUnit notDugIn = u;
    notDugIn.dugIn = false;
    CHECK(coverForFirepower(notDugIn, /*rearAttack=*/false, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                            fx.transFx) == -1);
}

// ---- The four firepower variants ----
// stat7=experience, stat8=quality, stat9=health, stat10=organization,
// stat11=morale per formula.h's own positional-assignment citation.

TEST_CASE("fpInfDefendAndCavalry: hand-computed vectors") {
    // v1: stat7=10 stat8=20 stat9=100 stat10=100 stat11=30 leaderInfl=40
    //     weaponPower=50 cover=10 men=200
    //   statTerm  = (40+10+20+30)*0.01 = 1.0
    //   coverTerm = 10*0.02+1.0 = 1.2
    //   weaponTerm= 50*0.01 = 0.5
    //   bodyTerm  = (((100*0.01)*200)*1.2)*(100*0.01) = (200*1.2)*1.0 = 240
    //   fp = trunc(240*0.5*1.2*1.0) = trunc(144.0) = 144
    {
        BattleUnit u = makeStatUnit(10, 20, 100, 100, 30, 200);
        FirepowerInputs in;
        in.leaderInfluence = 40;
        in.weaponPower = 50;
        in.cover = 10;
        CHECK(fpInfDefendAndCavalry(u, in) == 144);
    }
    // v2: stat7=5 stat8=5 stat9=50 stat10=80 stat11=10 leaderInfl=0
    //     weaponPower=20 cover=5 men=50
    //   statTerm=0.2 coverTerm=1.1 weaponTerm=0.2
    //   bodyTerm=((0.5*50)*1.2)*0.8 = (25*1.2)*0.8 = 24
    //   fp = trunc(24*0.2*1.1*0.2) = trunc(1.056) = 1
    {
        BattleUnit u = makeStatUnit(5, 5, 50, 80, 10, 50);
        FirepowerInputs in;
        in.leaderInfluence = 0;
        in.weaponPower = 20;
        in.cover = 5;
        CHECK(fpInfDefendAndCavalry(u, in) == 1);
    }
    // v3: stat7=1 stat8=1 stat9=99 stat10=99 stat11=1 leaderInfl=1
    //     weaponPower=99 cover=1 men=33 -- a truncation-direction case
    //   (Python cross-check: 1.567689... -> trunc 1)
    {
        BattleUnit u = makeStatUnit(1, 1, 99, 99, 1, 33);
        FirepowerInputs in;
        in.leaderInfluence = 1;
        in.weaponPower = 99;
        in.cover = 1;
        CHECK(fpInfDefendAndCavalry(u, in) == 1);
    }
}

TEST_CASE("fpInfAttackAndCavalry: hand-computed vectors incl. the chained integer heightFactor") {
    // v1: same stats as defend-v1, heightDelta=0 (flat ground: heightIntTerm
    //     = (10-0)*10 = 100, heightFactor=1.0)
    //   statTerm=1.0 weaponTerm=0.5
    //   bodyTerm=((100*0.01)*1.1*(100*0.01))*200 = (1.0*1.1*1.0)*200 = 220
    //   fp = trunc(220*1.0*0.5*1.0) = trunc(110.0) = 110
    {
        BattleUnit u = makeStatUnit(10, 20, 100, 100, 30, 200);
        FirepowerInputs in;
        in.leaderInfluence = 40;
        in.weaponPower = 50;
        CHECK(fpInfAttackAndCavalry(u, in, /*heightDelta=*/0) == 110);
    }
    // v2: defend-v2's stats, heightDelta=+2:
    //   heightIntTerm=(10-2*2)*10=60, heightFactor=0.6
    //   statTerm=0.2 weaponTerm=0.2
    //   bodyTerm=((0.8)*1.1*(0.5))*50 = 0.44*50 = 22
    //   fp = trunc(22*0.6*0.2*0.2) = trunc(0.528) = 0 (truncation-direction case)
    {
        BattleUnit u = makeStatUnit(5, 5, 50, 80, 10, 50);
        FirepowerInputs in;
        in.leaderInfluence = 0;
        in.weaponPower = 20;
        CHECK(fpInfAttackAndCavalry(u, in, /*heightDelta=*/2) == 0);
    }
    // v3: defend-v3's stats, heightDelta=-3 (negative delta: abs(-3)*-3=-9,
    //     heightIntTerm=(10-(-9))*10=190, heightFactor=1.9)
    //   (Python cross-check: -> 2)
    {
        BattleUnit u = makeStatUnit(1, 1, 99, 99, 1, 33);
        FirepowerInputs in;
        in.leaderInfluence = 1;
        in.weaponPower = 99;
        CHECK(fpInfAttackAndCavalry(u, in, /*heightDelta=*/-3) == 2);
    }
}

TEST_CASE("fpCavDismountedAttack: hand-computed vectors, FixedRng pins the myRandom roll") {
    // v1: defend-v1's stats, rawRoll=0 -> myRandomPercent=80 -> rollTerm=0.8
    //   statTerm=1.0
    //   bodyTerm=((1.0)*1.1*(1.0))*(200*0.8) = 1.1*160 = 176
    //   weaponTerm=0.5
    //   fp = trunc(0.8*1.0*176*0.5) = trunc(70.4) = 70
    {
        BattleUnit u = makeStatUnit(10, 20, 100, 100, 30, 200);
        FirepowerInputs in;
        in.leaderInfluence = 40;
        in.weaponPower = 50;
        FixedRng rng(0);
        CHECK(fpCavDismountedAttack(u, in, rng) == 70);
    }
    // v2: defend-v2's stats, rawRoll=32767 -> myRandomPercent=120 -> rollTerm=1.2
    //   statTerm=0.2
    //   bodyTerm=((0.8)*1.1*(0.5))*(50*0.8) = 0.44*40 = 17.6
    //   weaponTerm=0.2
    //   fp = trunc(1.2*0.2*17.6*0.2) = trunc(0.8448) = 0 (truncation-direction case)
    {
        BattleUnit u = makeStatUnit(5, 5, 50, 80, 10, 50);
        FirepowerInputs in;
        in.leaderInfluence = 0;
        in.weaponPower = 20;
        FixedRng rng(32767);
        CHECK(fpCavDismountedAttack(u, in, rng) == 0);
    }
}

TEST_CASE("fpInfCharge: hand-computed vectors incl. menRatio and the rollFactor zero-out") {
    // v1: rawRoll=0 -> myRandomPercent=80 -> rollFactor=trunc(80/100)=0 ->
    //     the "roughly 50/50 zero-out" branch: whole product is 0 regardless
    //     of the other operands.
    {
        BattleUnit u = makeStatUnit(10, 20, 100, 100, 30, 200);
        FirepowerInputs in;
        in.leaderInfluence = 40;
        in.weaponHthcf = 50;
        FixedRng rng(0);
        CHECK(fpInfCharge(u, in, /*menBeingAttacked=*/100, rng) == 0);
    }
    // v2: rawRoll=16384 -> myRandomPercent=100 -> rollFactor=1;
    //     menBeingAttacked=0 -> menRatio=1.0 (the "no defender count" default)
    //   statTerm=0.2 bodyTerm=17.6 (same as dismounted-v2's bodyTerm shape)
    //   weaponTerm(hthcf)=20*0.01=0.2
    //   fp = trunc(0.2*17.6*0.2*1*1.0) = trunc(0.704) = 0
    {
        BattleUnit u = makeStatUnit(5, 5, 50, 80, 10, 50);
        FirepowerInputs in;
        in.leaderInfluence = 0;
        in.weaponHthcf = 20;
        FixedRng rng(16384);
        CHECK(fpInfCharge(u, in, /*menBeingAttacked=*/0, rng) == 0);
    }
    // v3: stat7=1 stat8=1 stat9=99 stat10=99 stat11=1 leaderInfl=1 hthcf=99
    //     men=90 menBeingAttacked=40 (menRatio=trunc(90/40)=2)
    //     rawRoll=16384 -> rollFactor=1
    //   statTerm=0.04
    //   bodyTerm=((99*0.01)*1.1*(99*0.01))*(90*0.8) = (1.07811)*72 = 77.62392
    //   weaponTerm=0.99
    //   fp = trunc(0.04*77.62392*0.99*1*2) = trunc(6.14...) = 6
    {
        BattleUnit u = makeStatUnit(1, 1, 99, 99, 1, 90);
        FirepowerInputs in;
        in.leaderInfluence = 1;
        in.weaponHthcf = 99;
        FixedRng rng(16384);
        CHECK(fpInfCharge(u, in, /*menBeingAttacked=*/40, rng) == 6);
    }
}

// ---- Casualty formula + killed/wounded split ----

TEST_CASE("applyCasualties: hand-computed vectors incl. clamp edges and truncation") {
    // v1: firePower=200 cover=5 numThem=100 origMen=100 roll=0
    //   cover8=40; X=200-40*200*0.01=200-80=120; raw=120/(100*0.4)=120/40=3
    //   pct=3*0.01=0.03 (no clamp needed)
    //   rawMenKilled=100*0.03*2.5=7.5 -> menKilled=min(100,trunc(7.5))=7
    //   rollIdx=(0*6)/32768=0; killedFrac=28 woundedFrac=72
    //   killed=trunc(7*28*0.01)=trunc(1.96)=1; wounded=trunc(7*72*0.01)=trunc(5.04)=5
    {
        FixedRng rng(0);
        CasualtyResult r = applyCasualties(/*firePower=*/200, /*cover=*/5, /*numThem=*/100,
                                           /*origMen=*/100, rng);
        CHECK(r.menKilled == 7);
        CHECK(r.killed == 1);
        CHECK(r.wounded == 5);
    }
    // v2: pct clamps to 1.0 (firePower vastly exceeds numThem*k2):
    //   firePower=100000 cover=0 numThem=1 origMen=50 roll=16384
    //   X=100000 (cover=0); raw=100000/(1*0.4)=250000; pct=2500 -> clamp 1.0
    //   rawMenKilled=50*1.0*2.5=125 -> menKilled=min(50,125)=50 (origMen cap)
    //   rollIdx=(16384*6)/32768=3; killedFrac=31 woundedFrac=69
    //   killed=trunc(50*31*0.01)=trunc(15.5)=15; wounded=trunc(50*69*0.01)=trunc(34.5)=34
    {
        FixedRng rng(16384);
        CasualtyResult r = applyCasualties(100000, 0, 1, 50, rng);
        CHECK(r.menKilled == 50);
        CHECK(r.killed == 15);
        CHECK(r.wounded == 34);
    }
    // v3: the ORIGINAL has NO lower-bound clamp on `pct` (Task 9 fix round
    // -- an earlier pass of this port added one, an uncited deviation; see
    // formula.cpp's own citation: only `pct>1.0` is a real clamp,
    // `pct<0.0` is assert-only). A cover value large enough to drive `X`
    // negative therefore produces a genuinely NEGATIVE menKilled/killed/
    // wounded -- unrealistic with real corpus TERRFX.TXT cover ranges
    // (Prepared in [-2,5], Natural in [-6,4]) but the port's own faithful
    // behavior for this synthetic input, not a bug:
    //   firePower=100 cover=1000 numThem=100 origMen=50 roll=32767
    //   cover8=8000; X=100-8000*100*0.01=100-8000=-7900; raw=-7900/40=-197.5
    //   pct=-1.975 (NOT clamped)
    //   rawMenKilled=50*(-1.975)*2.5=-246.875 -> menKilled=min(50,trunc(-246.875))=-246
    //   rollIdx=(32767*6)/32768=5; killedFrac=33 woundedFrac=67
    //   killed=trunc(-246*33*0.01)=trunc(-81.18)=-81; wounded=trunc(-246*67*0.01)=trunc(-164.82)=-164
    {
        FixedRng rng(32767);
        CasualtyResult r = applyCasualties(100, 1000, 100, 50, rng);
        CHECK(r.menKilled == -246);
        CHECK(r.killed == -81);
        CHECK(r.wounded == -164);
    }
    // v4: a REALISTIC large-cover case (Natural's own corpus max, cover=4)
    // that still produces a small but valid clamp-free positive pct --
    // demonstrates truncation direction at the low end without leaving the
    // corpus-realistic range this port actually plays in:
    //   firePower=50 cover=4 numThem=100 origMen=30 roll=0
    //   cover8=32; X=50-32*50*0.01=50-16=34; raw=34/40=0.85; pct=0.0085
    //   rawMenKilled=30*0.0085*2.5=0.6375 -> menKilled=min(30,trunc(0.6375))=0
    {
        FixedRng rng(0);
        CasualtyResult r = applyCasualties(50, 4, 100, 30, rng);
        CHECK(r.menKilled == 0);
        CHECK(r.killed == 0);
        CHECK(r.wounded == 0);
    }
}

// ---- Supply gate ----

TEST_CASE("hasSupply: supply==0 is the only false case") {
    BattleUnit u;
    u.supply = 0;
    CHECK_FALSE(hasSupply(u));
    u.supply = 1;
    CHECK(hasSupply(u));
    u.supply = -1;  // never produced by a real load, but the gate is a bare != 0 test
    CHECK(hasSupply(u));
}

// ---- Surrender/desertion ----

TEST_CASE("surrenderOrDesertionCheck: hand-computed vectors per the shared trigger") {
    // v1: orgOffset=0 hltOffset=0 (org/health both >=17); threshold=110;
    //     loyalty+morale=40<=110; numUs=10>0; numThem/numUs=35/10=3(int)>2 -> true
    CHECK(surrenderOrDesertionCheck(/*numUs=*/10, /*numThem=*/35, /*leaderLoyalty=*/20, /*morale=*/20,
                                    /*organization=*/17, /*health=*/17));
    // v2: same stats, numThem=25 -> 25/10=2(int), NOT > 2 -> false
    CHECK_FALSE(surrenderOrDesertionCheck(10, 25, 20, 20, 17, 17));
    // v3: ratio condition holds (35/10=3>2) but loyalty+morale=180 > threshold(110) -> false
    CHECK_FALSE(surrenderOrDesertionCheck(10, 35, 90, 90, 17, 17));
    // v4: low org/health widen the threshold: orgOffset=12 hltOffset=12,
    //     threshold=134; loyalty+morale=120<=134; ratio=20/5=4>2 -> true
    CHECK(surrenderOrDesertionCheck(/*numUs=*/5, /*numThem=*/20, /*leaderLoyalty=*/60, /*morale=*/60,
                                    /*organization=*/5, /*health=*/5));
    // v5: numUs==0 -> always false regardless of the other terms
    CHECK_FALSE(surrenderOrDesertionCheck(0, 100, 0, 0, 17, 17));
}

// ---- Leader-death check ----

TEST_CASE("leaderDeathChanceWounded: base factor per context, clamped to [0,100]") {
    CHECK(leaderDeathChanceWounded(LeaderDeathContext::kNormal, 0.5) == 25.0);   // 0.5*0.5*100
    CHECK(leaderDeathChanceWounded(LeaderDeathContext::kHigh, 0.9) == 90.0);     // 1.0*0.9*100
    // 0.75*2.0*100=150, clamped to 100 (pctCasualties>1 is an out-of-contract
    // caller error, but the original's own assert-turned-clamp still bounds it)
    CHECK(leaderDeathChanceWounded(LeaderDeathContext::kOther, 2.0) == 100.0);
}

TEST_CASE("leaderDeathRoll: truncating (roll*100)/32768 idiom, edge at equality") {
    // roll(rawRoll=0)=(0*100)/32768=0; 0<50 -> true
    {
        FixedRng rng(0);
        CHECK(leaderDeathRoll(50.0, rng));
    }
    // roll(rawRoll=16384)=(1638400)/32768=50; 50<50 is FALSE (strict less-than,
    // not <=) -- the equality edge.
    {
        FixedRng rng(16384);
        CHECK_FALSE(leaderDeathRoll(50.0, rng));
    }
    // roll(rawRoll=32767)=99; 99<50 -> false
    {
        FixedRng rng(32767);
        CHECK_FALSE(leaderDeathRoll(50.0, rng));
    }
}

TEST_CASE("leaderWoundAmount: truncating (roll*130)/32768 idiom, 0..129 range") {
    FixedRng r0(0);
    CHECK(leaderWoundAmount(r0) == 0);
    FixedRng r1(16384);
    CHECK(leaderWoundAmount(r1) == 65);
    FixedRng r2(32767);
    CHECK(leaderWoundAmount(r2) == 129);  // never reaches the full 130
}

// ---- Morale-value formula + outcome dispatch ----

TEST_CASE("moraleCheckValue: hand-computed vectors, artillery vs non-artillery branches") {
    // Artillery: val=(leaderInfl+morale*3)*0.25*0.02 = (80+270)*0.25*0.02
    //          = 350*0.25*0.02 = 87.5*0.02 = 1.75
    CHECK(moraleCheckValue(/*leaderStat=*/80, /*morale=*/90, /*heightDelta=*/0,
                          /*terrainModMoraleBoost=*/0, /*isArtillery=*/true) == 1.75);
    // Non-artillery, no height/terrain: val=(70+240)*0.25*0.02 = 310*0.25*0.02
    //          = 77.5*0.02 = 1.55
    CHECK(moraleCheckValue(70, 80, 0, 0, false) == 1.55);
    // Non-artillery, heightDelta=-3 (sign=-1, so -heightDelta^2*sign = +9),
    // terrainModMoraleBoost=5:
    //   val = ((70+240)*0.25 - (9*9*-1)) - 5 = (77.5 - (-9)) - 5 = 86.5-5=81.5
    //   val *= 0.02 = 1.63 (Catch::Approx: chained double multiplies/
    //   subtracts accumulate a last-bit rounding difference from the
    //   literal `1.63` -- not a bug, plain IEEE-754 addition non-
    //   associativity, same tolerance every other float-formula test in
    //   this codebase would need for a multi-step chain).
    CHECK(moraleCheckValue(70, 80, -3, 5, false) == Catch::Approx(1.63));
}

TEST_CASE("moraleOutcome: tri-state dispatch, threshold edges") {
    // value > threshold -> kNoEvent
    CHECK(moraleOutcome(1.75, kBodyScaleDefend) == MoraleOutcome::kNoEvent);
    // 1.0 < value < threshold -> kMustRetreat
    CHECK(moraleOutcome(1.15, kBodyScaleDefend) == MoraleOutcome::kMustRetreat);
    // value <= 1.0 -> kCritical
    CHECK(moraleOutcome(0.5, kBodyScaleDefend) == MoraleOutcome::kCritical);
    // value == threshold exactly -> neither branch fires -> kCritical (the
    // original's own sequential-if shape, not else-if -- formula.h's citation)
    CHECK(moraleOutcome(kBodyScaleDefend, kBodyScaleDefend) == MoraleOutcome::kCritical);
}
