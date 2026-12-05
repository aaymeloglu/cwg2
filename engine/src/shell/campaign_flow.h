#pragma once

#include <filesystem>
#include <string>

#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/campaign_run.h"

namespace cwg2 {

struct AppContext;

// Shell side of a campaign (Stage 39 PR 1, lane C): staging battles and routing between the
// campaign screens. The headless state lives in rules/campaign_run.h on AppContext::campaign.

// Campaign select's START: load the .CMP and its .BTL, start the run for `side`, stage battle 1.
// False (with `error`) leaves ctx.campaign unset.
bool beginCampaign(AppContext& ctx, const std::filesystem::path& cmpPath, int side, std::string* error);

// Battle 1 of a campaign: load `stem` from its files into ctx.pendingBattle (human = run side, AI =
// the other), seed ctx.campaign->army from them, and request the briefing. The run's currentStem is
// not written here.
bool stageCampaignBattle(AppContext& ctx, const std::string& stem, std::string* error);

// The three ways a campaign battle's ScenarioSet is built (pins-reload §8), shared by the shell, the
// headless driver and the save restore. Each throws on a load failure.
// - Battle 1: the scenario's files (loadScenarioSet); run.army is seeded from them (seedArmy).
ScenarioSet loadFirstCampaignBattle(const GameDataPaths& paths, const std::filesystem::path& manifest,
                                    CampaignRun& run);
// - Battle 2+, at the hospital report's done: the reload 004aa7d0 (reloadRoster) over run.army with
//   the stem's files and the parked battle's Rng, then the map part and the carried roster
//   (loadCampaignBattleSet). Clears run.endedBattle; throws std::logic_error if none is parked.
ScenarioSet loadNextCampaignBattle(const GameDataPaths& paths, const std::filesystem::path& manifest,
                                   CampaignRun& run);
// - Battle 2+, from a save: `army` is as of that battle's load, after regeneration, so the roster is
//   the stem's .UDT with the org->unit copy 004ad3b0 over it (pins-reload §13). The copy reads each
//   org's weapon row by its id, first match; regeneration may have drawn a later row with the same
//   id, but WEAPON.TXT's repeated ids (150, 151, 550, 551) repeat the Full Supply the copy reads.
ScenarioSet loadCarriedCampaignBattle(const GameDataPaths& paths, const std::filesystem::path& manifest,
                                      const CampaignArmy& army);

// The battle-choice screen's START (0045a550): commit the picked stem on the run, then the battle end
// as routeCampaignAdvance's kNextBattle runs it.
void commitCampaignChoice(AppContext& ctx, const std::string& stem);

// The result screen's second click in a campaign: advance and route to the hospital report, the
// battle-choice screen, the campaign end, or (not found) a notice and the main menu.
void continueCampaign(AppContext& ctx, int column);

// continueCampaign's routing half (0042d020's second click after the advance, pins-flow §3.1).
// The result screen has parked the ended battle on ctx.campaign->endedBattle.
// - kNextBattle: the battle end (closeEndedBattle: vacate, hospital pass, fold), then the hospital
//   report (pins-interlude §1).
// - kChoice: parks the tokens on ctx.campaign and enters the battle-choice screen (0x3e3 with
//   [0x4ed188] set); the battle end runs at the pick.
// - kCampaignEnd: the campaign end (0x3db), with no battle end.
// - kNotFound, and a battle end that fails: a notice, the campaign cleared, the main menu.
void routeCampaignAdvance(AppContext& ctx, const CampaignAdvance& advance);

// The hospital report's done click (0x3d8 cmd 3, 00401000; pins-armory-screen.md §6.2): growth
// (004aab80, growEndedBattle) on the parked battle, then the Armory (0x3da). A run with no parked
// battle ends the campaign with a notice.
void continueAfterHospitalReport(AppContext& ctx);

// Stage 42: the Armory's done after prompt 399's Yes (004cb650 case 0, bytes 4cb9f9..4cba39): the
// reload 004aa7d0 over the carried army (loadNextCampaignBattle), which ends in the next battle's
// briefing. A battle that fails to load, or a run with no parked battle, ends the campaign with a
// notice.
void leaveArmory(AppContext& ctx);

}  // namespace cwg2
