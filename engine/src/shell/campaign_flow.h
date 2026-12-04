#pragma once

#include <filesystem>
#include <string>

#include "rules/campaign_run.h"

namespace cwg2 {

struct AppContext;

// Shell side of a campaign (Stage 39 PR 1, lane C): staging battles and routing between the
// campaign screens. The headless state lives in rules/campaign_run.h on AppContext::campaign.

// Campaign select's START: load the .CMP and its .BTL, start the run for `side`, stage battle 1.
// False (with `error`) leaves ctx.campaign unset.
bool beginCampaign(AppContext& ctx, const std::filesystem::path& cmpPath, int side, std::string* error);

// Load `stem` as the next campaign battle into ctx.pendingBattle (human = run side, AI = the other)
// and request the briefing. The run's currentStem is not written here. PR 1 loads the scenario fresh; PR 2 replaces the roster with the
// carried one (004aa7d0 merge) and loads only the map parts (004057a0).
bool stageCampaignBattle(AppContext& ctx, const std::string& stem, std::string* error);

// The battle-choice screen's START (0045a550): commit the picked stem on the run, then stage it as
// routeCampaignAdvance stages a next battle (a failed load ends the campaign the same way).
void commitCampaignChoice(AppContext& ctx, const std::string& stem);

// The result screen's second click in a campaign: advance and route to the next briefing, the
// battle-choice screen, the campaign end, or (not found) a notice and the main menu.
void continueCampaign(AppContext& ctx, int column);

// continueCampaign's routing half (0042d020's second click after the advance, pins-flow §3.1):
// kNextBattle stages the stem; kChoice parks the tokens on ctx.campaign and enters the battle-choice
// screen (0x3e3 with [0x4ed188] set); kCampaignEnd enters the campaign end (0x3db). kNotFound, and a
// next battle that fails to load, show a notice, clear the campaign and return to the main menu.
void routeCampaignAdvance(AppContext& ctx, const CampaignAdvance& advance);

// Stage 40: the hospital report's done click (0x3d8 cmd 3, pins-interlude §1): the Armory
// pass-through runs the reload (004aa7d0) over the carried army, loads the next battle's map
// (loadCampaignBattleSet) and opens its briefing. Seam body: stages ctx.campaign->currentStem
// from files, as PR 1 does; lane C implements the reload.
void continueAfterHospitalReport(AppContext& ctx);

}  // namespace cwg2
