#include "rules/armory.h"

// Stage 42 seam: stubs. Lane A ports each function from pins-armory-logic.md.

namespace cwg2 {

void armoryFightMarks(std::vector<OrgRecord>&, const std::vector<int>&, int) {}

std::vector<int> armoryStock(const std::vector<OrgRecord>&, const std::vector<CompactWeapon>& weapons,
                             const SpreadTable&, int, int) {
    return std::vector<int>(weapons.size(), 0);
}

std::vector<int> armoryCorps(const std::vector<OrgRecord>&, int) { return {}; }
std::vector<int> armoryDivisions(const std::vector<OrgRecord>&, int) { return {}; }
std::vector<int> armoryBrigades(const std::vector<OrgRecord>&, const SpreadTable&, int, int, ArmoryFilter) {
    return {};
}

int armoryCurrentWeapon(const OrgRecord&, const std::vector<CompactWeapon>&) { return -1; }

std::vector<int> armoryCards(const OrgRecord&, const std::vector<int>&, const std::vector<CompactWeapon>&) {
    return {};
}

int armoryTradeIn(const OrgRecord&, int, const std::vector<CompactWeapon>&) { return 0; }
int armoryFullSupplyCost(const OrgRecord&, int, const std::vector<CompactWeapon>&) { return 0; }

ArmoryPurchase armoryPurchase(OrgRecord&, int, std::vector<int>&, int&, const std::vector<CompactWeapon>&,
                              bool midBattle) {
    return midBattle ? ArmoryPurchase::kRefusedMidBattle : ArmoryPurchase::kRefusedFunds;
}

bool armoryCanDismiss(const CampaignRun&, int, bool) { return false; }
bool armoryDismiss(CampaignRun&, int) { return false; }

}  // namespace cwg2
