#pragma once

#include "battle/battle_model.h"
#include "shell/save_file.h"
#include "shell/screens/battle_screen_restore.h"

namespace cwg2 {

struct RestoredBattle {
    BattleModel model;
    BattleScreenRestore screen;
};

// Shared UI/CLI load boundary. Checks scenario references and both RNG
// streams before publishing any state, and re-applies the saved Abatis strips
// to the scenario map (TILEINFO.TXT names the Abatis overlays). Throws with a
// user-readable reason.
RestoredBattle restoreBattle(const SaveGame& save, ScenarioSet scenario, const TileInfoTable& tileInfo);

}  // namespace cwg2
