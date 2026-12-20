// Probe (#455 review): a deployed battery beside a .TMD ford hex (col 1 in 1..19) on real scenarios.
// Port answers: does admitsAt(flag 0) admit the ford hex, and does computeMovePath find a path at MP 0 / MP 20?
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/battle_state.h"
#include "rules/combat_basics.h"
#include "rules/movement.h"
#include "rules/retreat.h"
#include "rules/rule_tables.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iostream>
using namespace cwg2;
namespace fs = std::filesystem;
int main(int argc, char** argv) {
    const fs::path root = argv[1];
    GameDataPaths paths{root};
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    int scen = 0, probes = 0, admitted = 0, path0 = 0, path20 = 0, printed = 0;
    for (const auto& e : fs::directory_iterator(paths.scenarioDir())) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext != ".nsc") continue;
        try {
            const ScenarioSet set = loadScenarioSet(paths, e.path());
            const RuleTables t{unitTypes, weapons, set.map, tileInfo, terrFx, transFx};
            BattleState st = buildBattleState(set);
            ++scen;
            int battery = -1;
            for (size_t i = 0; i < st.units.size() && battery < 0; ++i)
                if (BattleState::occupiesBoard(st.units[i]) && unitClassOf(st.units[i], unitTypes) == 7 &&
                    weaponIntCol(st.units[i], weapons, "Range", 0) > 1)
                    battery = int(i);
            if (battery < 0) continue;
            for (int c = 0; c < set.map.info.xsize; ++c)
                for (int r = 0; r < set.map.info.ysize; ++r) {
                    const MapHex* h = hexAt(set.map, hexIdOf(c, r));
                    if (!h || h->terrModIdx < 0 || size_t(h->terrModIdx) >= set.map.terrainMods.size()) continue;
                    const auto& raw = set.map.terrainMods[size_t(h->terrModIdx)].raw;
                    if (raw.size() < 2 || raw[1] < 1 || raw[1] > 19 || !st.unitsAt(hexIdOf(c, r)).empty()) continue;
                    if (!originalHexOnMap(set.map, c, r)) continue;
                    for (const auto& [nc, nr] : hexNeighbors(c, r)) {
                        if (!inMapBounds(set.map, nc, nr) || !originalHexOnMap(set.map, nc, nr)) continue;
                        if (!st.unitsAt(hexIdOf(nc, nr)).empty()) continue;
                        BattleState s2 = st;
                        s2.moveUnit(battery, hexIdOf(nc, nr));
                        s2.units[size_t(battery)].formation = 1;
                        ++probes;
                        const bool adm = admitsAt(s2, battery, c, r, t, false);
                        admitted += adm;
                        s2.units[size_t(battery)].mp = 0;
                        const bool p0 = !computeMovePath(s2, battery, unitTypes, set.map, tileInfo, terrFx, transFx,
                                                         hexIdOf(c, r)).empty();
                        s2.units[size_t(battery)].mp = 20;
                        const bool p20 = !computeMovePath(s2, battery, unitTypes, set.map, tileInfo, terrFx,
                                                          transFx, hexIdOf(c, r)).empty();
                        path0 += p0;
                        path20 += p20;
                        if (printed < 5) {
                            ++printed;
                            std::cout << e.path().stem().string() << " ford " << hexIdOf(c, r) << " col1 " << raw[1]
                                      << " from " << hexIdOf(nc, nr) << " admits " << adm << " path@MP0 " << p0
                                      << " path@MP20 " << p20 << "\n";
                        }
                        break;
                    }
                }
        } catch (const std::exception& ex) { std::cout << "ERR " << e.path() << " " << ex.what() << "\n"; }
    }
    std::cout << "scenarios " << scen << " probes " << probes << " admitsAt " << admitted << " path@MP0 " << path0
              << " path@MP20 " << path20 << "\n";
}
