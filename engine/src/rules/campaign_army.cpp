#include "rules/campaign_army.h"

// Stage 40 seam bodies: seedArmy and loadArmyTables are complete; the reload's steps are
// placeholders lane A replaces (pins-reload.md).

namespace cwg2 {

CampaignArmy seedArmy(const Roster& roster) { return CampaignArmy{roster.orgs, roster.leaders}; }

ArmyTables loadArmyTables(const GameDataPaths& paths) {
    ArmyTables t;
    t.unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    t.weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    t.branches = loadBranchTable(paths.spreadDir() / "BRANCH.TXT");
    t.ranks = loadRankTable(paths.spreadDir() / "RANK.TXT");
    return t;
}

std::vector<CompactWeapon> compactWeapons(const SpreadTable&) { return {}; }

void mergeOrgs(CampaignArmy&, const std::vector<OrgRecord>&, int) {}

void mergeLeaders(CampaignArmy&, const std::vector<LeaderRecord>&) {}

void fillVacancies(CampaignArmy&, const ArmyTables&, Rng&) {}

void regenerateRegiments(CampaignArmy&, const std::vector<CompactWeapon>&, Rng&) {}

void copyOrgToUnits(const CampaignArmy&, std::vector<UnitRecord>&, const std::vector<CompactWeapon>&) {}

std::vector<UnitRecord> reloadRoster(CampaignArmy&, const RosterRecords& next, int, const ArmyTables&, Rng&) {
    return next.units;
}

}  // namespace cwg2
