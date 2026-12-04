#pragma once

#include "battle/battle_model.h"
#include "gamedata/gamedata_paths.h"
#include "rules/campaign_run.h"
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

// Stage 39: the campaign a version-6 save resumes. Re-reads the .CMP (saved.cmpFile, case-insensitive in
// paths.campaignDir()) and its .BTL, then rules' resumeCampaign applies the saved state. Throws
// std::runtime_error if the files are missing or unreadable.
CampaignRun restoreCampaign(const GameDataPaths& paths, const CampaignSave& saved);

}  // namespace cwg2
