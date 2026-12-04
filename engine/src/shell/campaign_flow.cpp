#include "shell/campaign_flow.h"

// Seam stubs: default bodies so lane B links. Lane C replaces this file
// (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md, C1).

namespace cwg2 {

bool beginCampaign(AppContext&, const std::filesystem::path&, int, std::string* error) {
    if (error) *error = "campaigns not wired yet";
    return false;
}

bool stageCampaignBattle(AppContext&, const std::string&, std::string* error) {
    if (error) *error = "campaigns not wired yet";
    return false;
}

void continueCampaign(AppContext&, int) {}

}  // namespace cwg2
