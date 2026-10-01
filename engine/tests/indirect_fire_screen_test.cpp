#include <catch2/catch_test_macros.hpp>

#include <string>

#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "shell/prefs.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::Harness;
using cwg2::test::makeBareMap;

namespace {
const std::string kWeaponTextIndirect =
    "ID\tFull Supply\tSupply Cost\tRange\tIndirect?\tCanSee\tCan't See\r\n"
    "501\t8\t5\t0\t0\t0\t0\r\n505\t8\t5\t5\t0\t0\t0\r\n506\t8\t5\t5\t2\t100\t60\r\n";
// LOS keys MapHex::u2 (P-9/X-1): only the TRANSFX row is needed; the tree hex
// itself is marked in makeArtilleryModel via u2.
const std::string kTransFxTextWithTree = cwg2::test::kTransFxText + cwg2::rules_test::kTransFxTreeRow;

void installTrees(Harness& h) { cwg2::test::writeTextFile(h.dir / "SPREAD" / "TRANSFX.TXT", kTransFxTextWithTree); }

// resolveTestRoster's shape against kWeaponTextIndirect (charge_screen_test.cpp's
// resolveChargeRoster precedent: resolve locally rather than add a shared helper).
Roster resolveIndirectRoster(std::vector<UnitRecord> units) {
    const SpreadTable unitTypes = parseSpreadTable(reinterpret_cast<const uint8_t*>(cwg2::test::kUnitTypeText.data()),
                                                   cwg2::test::kUnitTypeText.size(), "UNITTYPE.TXT");
    const SpreadTable weapons = parseSpreadTable(reinterpret_cast<const uint8_t*>(kWeaponTextIndirect.data()),
                                                 kWeaponTextIndirect.size(), "WEAPON.TXT");
    return resolveRoster(std::move(units), {}, {}, unitTypes, weapons);
}

// Confederate artillery (9003, deployed) at 505; Union infantry at 509;
// a tree at 507 when `tree`. Vertical line, no spine pair.
BattleModel makeArtilleryModel(int weaponId, bool tree, int unionHex = 509) {
    ScenarioSet set = makeBareMap();
    if (tree) set.map.hexes[size_t(5 * 30 + 7)].u2 = 32768;  // hex 507: TRANSFX Tree key
    UnitRecord gun;
    gun.id = 1; gun.side = 0; gun.hexId = 505; gun.movePoints = 5; gun.unitTypeId = 9003;
    gun.weaponId = weaponId; gun.origMen = gun.men = 100; gun.u8 = 85;
    UnitRecord foe;
    foe.id = 2; foe.side = 1; foe.hexId = unionHex; foe.movePoints = 5; foe.unitTypeId = 9001;
    foe.weaponId = 501; foe.origMen = foe.men = 100; foe.u7 = 82; foe.u8 = 85;
    set.roster = resolveIndirectRoster({gun, foe});
    set.placement = buildPlacement(set.roster.units);
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].formation = 1;  // deployed: clears the unlimber gate
    return m;
}
}  // namespace

TEST_CASE("Line of Fire preference gates direct-fire shading and clicks", "[stage14][line-of-fire]") {
    for (bool lineOfFire : {true, false}) {
        INFO("lineOfFire=" << lineOfFire);
        Harness h(kWeaponTextIndirect);
        installTrees(h);
        Prefs prefs;
        prefs.lineOfFire = lineOfFire;
        h.ctx.prefs = &prefs;
        BattleScreen s(makeArtilleryModel(505, /*tree=*/true));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.devSelectHex(505));  // no org table: auto-select finds no unit
        REQUIRE(s.devAttackRangePtr());
        CHECK(s.devAttackRangePtr()->count(509) == (lineOfFire ? 0u : 1u));
        const BattleState before = s.model().state;
        const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
        CHECK(r.ok == !lineOfFire);
        if (lineOfFire) {
            CHECK(s.model().state == before);
            CHECK_FALSE(s.turnModalOpen());      // no "no chance" modal
            CHECK(s.hud().messageText().empty()); // no hint text, No_sir only
            CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);  // 00490330 default: audio_PlaySfx(4,1)
        }
    }
}

TEST_CASE("Line of Fire never blocks an indirect weapon's shading", "[stage14][line-of-fire]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    Prefs prefs;  // lineOfFire defaults on
    h.ctx.prefs = &prefs;
    BattleScreen s(makeArtilleryModel(506, /*tree=*/true));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));  // no org table: auto-select finds no unit
    REQUIRE(s.devAttackRangePtr());
    CHECK(s.devAttackRangePtr()->count(509) == 1u);
    REQUIRE(BattleScreenTestApi::devIndirectBlindPtr(s));
    CHECK(BattleScreenTestApi::devIndirectBlindPtr(s)->count(509) == 1u);
}
