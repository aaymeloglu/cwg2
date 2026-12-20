#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>

#include "rules/ai_planner.h"
#include "rules/battle_state.h"
#include "rules/campaign_run.h"

namespace cwg2 {

// Port-native INI format; not an original .SAV/.SAF importer. Additive keys and
// sections keep the version unless an older build would misread the file without
// them: version 3's keys need a restore default, and a pre-version-4 build would
// silently ignore version 4's [map] and bring the stripped Abatis back. Version 2 drops the per-unit leader pool and the
// leader assigned flag; a version-1 file still loads and restoreBattle completes
// it. Version 3 adds the per-unit attachedorgidx= (roster +0xc4) and
// defensesthisturn= (roster +0xcc); restoreBattle gives a version-1 or -2 unit
// the scenario's attached org and 0 defenses (docs/formats/sav.md). Version 4 adds
// [map] abatisstripped= (BattleState::abatisStrippedHexes, #61); an older file has none.
// Version 5 adds the live per-hex VP state to [vp]: hexvp= (BattleState::vpPairs), meleevpcount=
// (meleeVpCounts) and pts_from_VPs= (vpFromHexes); an older build would drop them and revert every changed
// VP hex. An older file has none: its hexes read the map and pts_from_VPs starts 0. Bound: a pre-version-5
// file's victory_pts=/vphexvalue= were never seeded from the .SCF VP= pair and carry the removed per-step
// award, so its totals do not match the original's.
// Version 6 adds [campaign] (the CampaignSave of a campaign battle) and its [campaignbattle <i>] history
// rows. An older build would load the battle as standalone and lose the campaign. A file older than 6,
// or a 6 without [campaign], is a standalone battle.
// Version 7 (Stage 40) adds the campaign army, [armyorg <i>] and [armyleader <i>] (CampaignSave::army),
// and the leader keys minted=, woundedthisbattle=, homeorgid= and name= and the org key name=. An older
// build would restore a battle-2+ campaign battle from the files and lose the army. A version-6 campaign
// save is refused (it holds no army). The leader and org keys were written from the Stage 40 seam on, so
// a version-6 file may carry them; one without them takes the defaults of pins-writeback §9 (a) in
// restoreBattle.
// Stage 41 adds the unit keys combatcounter= (+0xd4), menatremoval= and menatstart= under version 7,
// without a bump: an older version-7 build ignores them and loses
// the counts, but misreads nothing else. A file without them reads counter 0, no removal (-1) and the
// saved men as the start.
// Stage 44 adds fleemode= (+0xe4) and fleetarget= (+0xe8) the same way and drops the never-set fleeing=;
// a file without them reads (0, 99999), and an older build ignores them.
// Stage 51 adds [campaign] reporttext0=/reporttext1= (CampaignSave::reportText) the same way: a file
// without them shows an empty in-battle Hospital Report.
// Limited visibility adds fogofwar=, lineofsight= and each unit's spotted=. Older saves
// use Full Visibility. Mid-half discoveries survive a save even beyond current spotting range.
// Version 8 carries engineered abatis and ruined forts. Versions 1 to 7 have neither.
// Version 9 distinguishes panel edits (including blank names) from scenario defaults.
// Version 10 adds [map] pontoonedits= (BattleState::pontoonEdits, #333): an older build would drop the
// bridges while keeping the Engineers they consumed deleted.
inline constexpr int kSaveFormatVersion = 10;
inline constexpr int kFirstArmySaveVersion = 7;
inline constexpr int kFirstSaveFormatVersion = 1;

struct SaveGame {
    int version = kSaveFormatVersion;
    std::string scenarioStem;
    std::string displayName;
    BattleState state; // includes ordered occupancy and the AI seats; no duplicate stack snapshot
    int playerSide = 0;
    bool night = false;  // the live art flag when saved; restore recomputes it from state.turn (#146)
    std::optional<int> selectedUnit;
    std::string rngState, aiRngState;
    std::array<std::optional<AiPlan>, 2> aiPlans;
    std::optional<CampaignSave> campaign;  // set for a battle fought in a campaign (Stage 39)
    // The file holds the Stage 40 leader and org keys (minted=, woundedthisbattle=, homeorgid=,
    // name=): every version-7 file, and a version-6 file written since the seam. restoreBattle keeps
    // them; without them it defaults them (pins-writeback §9 (a)).
    bool leaderFieldsSaved = true;
    bool origVpSaved = true; // Older saves lack [vp] orig_VP=. Restore from the .SCF in that case.
    bool operator==(const SaveGame&) const = default;
};

// Parsing rejects unsupported versions, malformed known values and invalid
// state/index domains. Unknown keys are ignored; absent optional fields retain
// defaults. Scenario-dependent references and complete RNG streams are checked
// by restoreBattle before the UI or CLI can enter a loaded battle.
std::string writeSaveText(const SaveGame& save);
std::optional<SaveGame> parseSaveText(const std::string& text, std::string* err);

// Scenario-independent domain checks (version, sides, indices, occupancy
// index). parseSaveText runs this before returning; restoreBattle runs it
// again on a caller-built SaveGame. Throws std::runtime_error on failure.
void validateSaveState(const SaveGame& save);

bool writeSaveFile(const std::filesystem::path& path, const SaveGame& save);
std::optional<SaveGame> loadSaveFile(const std::filesystem::path& path, std::string* err);

// Original manifests have a root savegame= key; native saves have [save].
// See docs/formats/sav.md for the original manifest/session split.
bool looksLikeOriginalSav(const std::string& text);

}  // namespace cwg2
