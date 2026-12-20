// Throwaway: every scenario's turn-1 on-board units, on a hex 00475620 rejects?
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include <filesystem>
#include <iostream>
#include <algorithm>
#include <cctype>
using namespace cwg2;
namespace fs = std::filesystem;
int main(int argc, char** argv) {
    const fs::path root = argv[1];
    GameDataPaths paths{root};
    int scen = 0, units = 0, off = 0;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext != ".nsc") continue;
        try {
            const ScenarioSet set = loadScenarioSet(paths, e.path());
            const BattleState st = buildBattleState(set);
            ++scen;
            for (size_t i = 0; i < st.units.size(); ++i) {
                const auto& u = st.units[i];
                if (!BattleState::occupiesBoard(u)) continue;
                ++units;
                const auto [c, r] = hexColRow(u.hexId);
                if (!originalHexOnMap(set.map, c, r)) {
                    ++off;
                    std::cout << e.path().stem().string() << " unit " << i << " side " << u.side << " hex " << u.hexId << "\n";
                }
            }
        } catch (const std::exception& ex) { std::cout << "ERR " << e.path() << " " << ex.what() << "\n"; }
    }
    std::cout << "scenarios " << scen << " on-board units " << units << " off-playable " << off << "\n";
}
