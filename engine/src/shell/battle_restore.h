#pragma once

#include <filesystem>
#include <optional>

#include "battle/battle_model.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/terrfx.h"
#include "rules/campaign_run.h"
#include "shell/save_file.h"
#include "shell/screens/battle_screen_restore.h"

namespace cwg2 {

struct RestoredBattle {
    BattleModel model;
    BattleScreenRestore screen;
};

// Shared UI/CLI load boundary. Checks scenario references and both RNG
// streams before publishing any state, and re-applies saved terrain changes
// to the fresh map. Building works requires the scenario terrain tables. Throws with a
// user-readable reason.
RestoredBattle restoreBattle(const SaveGame& save, ScenarioSet scenario, const TileInfoTable& tileInfo,
                             const TransFxTable& trans = {});

// Stage 39: the campaign a campaign save resumes. Re-reads the .CMP (saved.cmpFile, case-insensitive in
// paths.campaignDir()) and its .BTL, then rules' resumeCampaign applies the saved state. Throws
// std::runtime_error if the files are missing or unreadable.
CampaignRun restoreCampaign(const GameDataPaths& paths, const CampaignSave& saved);

// The UI and CLI load: `save` over the scenario at `manifest`, and its campaign if it has one. A
// standalone save and battle 1 of a campaign restore over the scenario's files; a campaign's battle
// 2+ over the saved army (loadCarriedCampaignBattle, pins-reload §13). Throws with a user-readable
// reason.
struct RestoredSave {
    RestoredBattle battle;
    std::optional<CampaignRun> campaign;
};
RestoredSave restoreSave(const GameDataPaths& paths, const std::filesystem::path& manifest, const SaveGame& save);

}  // namespace cwg2
