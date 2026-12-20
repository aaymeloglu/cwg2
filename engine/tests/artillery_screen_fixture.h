// The deployed-gun screen fixture shared by the indirect-fire and leader-question screen tests: a
// Confederate gun on 505 facing Union infantry, its weapon tables and terrain, and the entry that
// selects the gun with rows 5..9 clear of the HUD bar.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "battle_screen_test_util.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen.h"
#include "shell_test_util.h"

namespace cwg2::test {

inline const std::string kWeaponTextIndirect =
    "ID\tFull Supply\tSupply Cost\tRange\tIndirect?\tCanSee\tCan't See\r\n"
    "501\t8\t5\t0\t0\t0\t0\r\n505\t8\t5\t5\t0\t0\t0\r\n506\t8\t5\t5\t2\t100\t60\r\n";
// kWeaponTextIndirect plus a heavy "Power" column (same ids and row order, so
// the roster's weapon indices still match): enough fire for a firepower
// multiplier to show in whole men.
inline const std::string kWeaponTextIndirectHeavy =
    "ID\tFull Supply\tSupply Cost\tRange\tIndirect?\tCanSee\tCan't See\tPower\r\n"
    "501\t8\t5\t0\t0\t0\t0\t10\r\n505\t8\t5\t5\t0\t0\t0\t10\r\n506\t8\t5\t5\t2\t100\t60\t200\r\n";
inline void installDeployedGunTerrain(Harness& h) {
    cwg2::test::writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT",
        cwg2::test::kTerrFxText +
            "1\tGrass\t7\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n");
}

inline // Confederate artillery (9003, deployed) at 505; Union infantry at each of
// `unionHexes` (state ids 1, 2, ... in order), then Confederate infantry at each
// of `confedHexes`; a tree at 507 when `tree`. Vertical line, no spine pair.
BattleModel makeArtilleryModel(int weaponId, bool tree, std::vector<int> unionHexes = {509},
                               std::vector<int> confedHexes = {}) {
    ScenarioSet set = makeBareMap();
    if (tree) set.map.hexes[size_t(5 * 30 + 7)].u2 = 32768;  // hex 507: TRANSFX Tree key
    UnitRecord gun;
    gun.id = 1; gun.side = 0; gun.hexId = 505; gun.movePoints = 5; gun.unitTypeId = 9003;
    gun.weaponId = weaponId; gun.origMen = gun.men = 100; gun.u8 = 85;
    std::vector<UnitRecord> units{gun};
    for (int hex : unionHexes) {
        UnitRecord foe;
        foe.id = int(units.size()) + 1; foe.side = 1; foe.hexId = hex; foe.movePoints = 5; foe.unitTypeId = 9001;
        foe.weaponId = 501; foe.origMen = foe.men = 100; foe.u7 = 82; foe.u8 = 85;
        units.push_back(foe);
    }
    for (int hex : confedHexes) {
        UnitRecord own;
        own.id = int(units.size()) + 1; own.side = 0; own.hexId = hex; own.movePoints = 5; own.unitTypeId = 9001;
        own.weaponId = 501; own.origMen = own.men = 100; own.u7 = 82; own.u8 = 85;
        units.push_back(own);
    }
    set.roster = cwg2::test::resolveCorpsRoster(std::move(units), kWeaponTextIndirect);
    set.placement = buildPlacement(set.roster.units);
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].formation = 1;  // deployed: clears the unlimber gate
    m.state.units[0].stat9 = 85;     // clears 00464e50's 1.1 floor
    return m;
}

// Select the 505 gun and scroll so rows 5..9 sit clear of the bottom HUD bar.
inline void enterWithGunSelected(BattleScreen& s, Harness& h) {
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    REQUIRE(s.devCamera());
    s.devCamera()->scrollTo(0, 4);
    for (int row : {5, 6, 8, 9}) {
        const ScreenXY xy = hexToScreen(*s.camera(), 5, row);
        const std::optional<HexRef> hex = pixelToHex(*s.camera(), xy.x + 35, xy.y + 30);
        REQUIRE(hex);
        REQUIRE(hex->col * 100 + hex->row == 500 + row);
        REQUIRE_FALSE(BattleHud::bottomBarRect().contains(xy.x + 35, xy.y + 30));  // clear of the HUD bar
    }
}
}  // namespace cwg2::test
