#include "rules/campaign_run.h"

#include "gamedata/resolve_sibling.h"

// Seam stubs: default-returning bodies so lanes B and C link. Lane A replaces this file
// (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md, A1).

namespace cwg2 {

std::string firstBattleStem(const BattleTable&) { return {}; }

CampaignRun startCampaign(CampaignInfo info, BattleTable table, int side) {
    CampaignRun run;
    run.info = std::move(info);
    run.table = std::move(table);
    run.side = side;
    return run;
}

int outcomeColumn(int playerTier, int) { return playerTier; }

void recordBattle(CampaignRun&, const std::string&, int, const std::array<int, 2>&,
                  const std::array<int, 2>&, const std::array<int, 2>&) {}

CampaignAdvance advanceCampaign(CampaignRun&, int) { return {}; }

int campaignGrade(const CampaignRun&) { return 3; }

// LANE C LOCAL STUB (drop at merge): lane A's contract additions (stage39-a dfcfa1f), defaulted so
// lane C links. loadCampaignFiles mirrors lane A's body in gamedata/campaign.cpp.
void commitBattleChoice(CampaignRun&, const std::string&) {}

CampaignFiles loadCampaignFiles(const std::filesystem::path& cmpPath) {
    CampaignFiles out;
    out.info = loadCampaignInfo(cmpPath);
    out.table = loadBattleTable(resolveSiblingCaseInsensitive(cmpPath.parent_path(), out.info.database));
    return out;
}

}  // namespace cwg2
