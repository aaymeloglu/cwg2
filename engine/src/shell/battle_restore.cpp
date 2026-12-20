#include "shell/battle_restore.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <stdexcept>
#include <vector>

#include "assets/parse_util.h"
#include "gamedata/campaign.h"
#include "gamedata/resolve_sibling.h"
#include "rules/abatis_strip.h"
#include "rules/leader_replacement.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "rules/spotting.h"
#include "shell/campaign_flow.h"

namespace cwg2 {
namespace {

// The scenario's row with the fields play may change copied from the save. Every other
// field is a load-time fact buildBattleState derives, so a valid save equals this row.
// Org: 00463600 writes the commander (463630), 004637e0 clears pool slots.
OrgState withSavedMutables(OrgState authored, const OrgState& saved) {
    authored.commanderIdx = saved.commanderIdx;
    authored.poolIdx = saved.poolIdx;
    return authored;
}
// Leader: health (00462b80), +0x90 and +0x94 (00462cf0), and +0x84, which the port maintains wherever
// it changes which org names a leader (pins-writeback §6).
LeaderState withSavedMutables(LeaderState authored, const LeaderState& saved) {
    authored.health = saved.health;
    authored.outOfAction = saved.outOfAction;
    authored.woundedThisBattle = saved.woundedThisBattle;
    authored.homeOrgId = saved.homeOrgId;
    if (saved.renamed) {
        authored.renamed = true;
        authored.name = saved.name;
    }
    return authored;
}

// A file without the Stage 40 keys (written before the seam) takes pins-writeback §9 (a)'s defaults:
// the org names and every authored leader's minted flag, name and portrait are the scenario's; a row
// past the scenario's leaders is a mint; no leader is wounded this battle; and +0x84 is the
// scenario's, then the last org naming the leader in the saved table (00408b70's org pass,
// deriveHomeOrgIds). Only a standalone battle reaches this: the parser refuses a campaign save older
// than version 7.
void defaultStage40Fields(BattleState& state, const BattleState& authored) {
    for (size_t i = 0; i < state.orgs.size(); ++i) state.orgs[i].name = authored.orgs[i].name;
    for (size_t i = 0; i < state.leaders.size(); ++i) {
        LeaderState& l = state.leaders[i];
        const bool fromFile = i < authored.leaders.size();
        l.minted = fromFile ? authored.leaders[i].minted : true;
        l.woundedThisBattle = false;
        l.homeOrgId = fromFile ? authored.leaders[i].homeOrgId : kNoneId;
        l.name = fromFile ? authored.leaders[i].name : std::string();
        l.portraitGfxId = fromFile ? authored.leaders[i].portraitGfxId : 0;
    }
    deriveHomeOrgIds(state);
}

// Leader ids. A version-1 file may lack them (the parser leaves kNoneId): an authored row
// then takes the scenario's id (every authored row is compared with the scenario later).
// A minted row's id must be the one 0041de30 gave it: the per-side counters increment
// before use (41de3e/41de54) and only 004d9920 raises them, at load, so within one battle
// the mints of a side are consecutive from max(base, largest id); a version-1 row without
// an id takes that value. A minted row's u6..u8 are not checked: a version-1 file may hold
// the old port's copied triad and keeps it when re-saved. Port bound: the original's counter
// lives for the whole process, so a reload after a mint, or the leader dialog 0041d130,
// makes it skip ids; the port's saves never do.
void resolveLeaderIds(std::vector<LeaderState>& leaders, const std::vector<LeaderState>& authored, int version) {
    for (size_t i = 0; i < leaders.size(); ++i) {
        LeaderState& l = leaders[i];
        if (i < authored.size()) {
            if (version == kFirstSaveFormatVersion && l.id == kNoneId) l.id = authored[i].id;
            continue;
        }
        const int expected = nextMintedLeaderId(std::span(leaders).first(i), l.side);
        if (version == kFirstSaveFormatVersion && l.id == kNoneId) l.id = expected;
        if (l.id != expected) throw std::runtime_error("save minted leader id does not match the mint counter");
    }
}

// Unit roster index -> the value of `field` buildBattleState gave that unit.
std::vector<int> authoredByRoster(const BattleState& authored, size_t rosterUnits, int BattleUnit::*field) {
    std::vector<int> out(rosterUnits, -1);
    for (const auto& u : authored.rosterRecords())
        if (u.rosterIndex >= 0 && size_t(u.rosterIndex) < out.size()) out[size_t(u.rosterIndex)] = u.*field;
    return out;
}

// A version-1 save without [org N] sections predates the org table (docs/formats/sav.md).
// Seeding overwrites the org table, every unit's orgIdx and every authored leader's
// side, branchId, rankId and rankIdx with the scenario's values, which no earlier writer
// changed, and derives what the old port's replacements imply:
// - outOfAction: the scenario's flag, or set when the saved health is 1..60 — the old
//   port replaced every such leader, and 00462cf0 sets +0x90 on a replacement except at
//   health 0 (462d71, 462e4f);
// - a pool slot whose leader now leads a unit other than as its scenario leader is
//   emptied, as 004637e0 empties the slot of a leader it takes (46382b).
// Health is re-based: the old port started every leader at 100, so the damage taken
// (100 - saved) is applied to the .LDR f10 start, floored at 0. A unit the old port
// trapped (men 0, outcome not 5) still counts for orgHasUnit and referencedLeaders.
void seedMissingLeaderChain(BattleState& state, const BattleState& authored, const std::vector<int>& orgOf) {
    const std::vector<int> authoredLeaderOf = authoredByRoster(authored, orgOf.size(), &BattleUnit::leaderIdx);
    std::vector<bool> movedOntoUnit(state.leaders.size());
    for (auto& u : state.rosterRecords()) {
        u.orgIdx = orgOf[size_t(u.rosterIndex)];
        if (u.leaderIdx >= 0 && u.leaderIdx != authoredLeaderOf[size_t(u.rosterIndex)])
            movedOntoUnit[size_t(u.leaderIdx)] = true;
    }
    state.orgs = authored.orgs;
    for (OrgState& org : state.orgs)
        for (int& slot : org.poolIdx)
            if (slot >= 0 && size_t(slot) < movedOntoUnit.size() && movedOntoUnit[size_t(slot)]) slot = -1;
    for (size_t i = 0; i < authored.leaders.size(); ++i) {
        LeaderState& l = state.leaders[i];
        const bool replacedByOldPort = l.health >= 1 && l.health <= 60;
        l.side = authored.leaders[i].side;
        l.branchId = authored.leaders[i].branchId;
        l.rankId = authored.leaders[i].rankId;
        l.rankIdx = authored.leaders[i].rankIdx;
        l.outOfAction = authored.leaders[i].outOfAction || replacedByOldPort;
        l.health = std::max(0, authored.leaders[i].health - (100 - l.health));
    }
}

}  // namespace

RestoredBattle restoreBattle(const SaveGame& save, ScenarioSet scenario, const TileInfoTable& tileInfo,
                             const TransFxTable& trans) {
    validateSaveState(save);
    auto require = [](bool valid, const char* message) {
        if (!valid) throw std::runtime_error(message);
    };
    BattleState state = save.state;
    if (!save.origVpSaved) state.origVp = scenario.info.initialVp();
    require(state.firstPlayer == scenario.info.firstPlayer, "save does not match the scenario's opening side");
    // 00462f90 appends minted leaders after the .LDR rows.
    require(state.leaders.size() >= scenario.roster.leaders.size(), "save leader table does not match the scenario");
    require(scenario.manifestPath.empty() ||
            equalsIgnoreCase(scenario.manifestPath.stem().string(), save.scenarioStem),
            "save does not match the scenario name");
    std::vector<bool> seen(scenario.roster.units.size());
    for (const auto* units : {&state.units, &state.pendingReinforcements}) {
        const bool pending = units == &state.pendingReinforcements;
        for (const auto& unit : *units) {
            const UnitRecord* record = unitRecordOf(unit, scenario.roster);
            require(record != nullptr, "save unit references an absent roster entry");
            require(!seen[size_t(unit.rosterIndex)], "duplicate saved roster entry");
            seen[size_t(unit.rosterIndex)] = true;
            const UnitRecord& authored = *record;
            require(unit.side == authored.side, "save unit side does not match its roster");
            // These joins are immutable in the current port. Leader assignment
            // changes during combat and is validated by bounds instead.
            require(unit.unitTypeIdx == scenario.roster.unitTypeIndex(authored) &&
                    unit.weaponIdx == scenario.roster.weaponIndex(authored),
                    "save unit type or weapon does not match the scenario tables");
            require(unit.leaderIdx >= -1 &&
                    (unit.leaderIdx == -1 || size_t(unit.leaderIdx) < state.leaders.size()),
                    "save unit references an absent leader");
            require(pending ? unit.arrivalTurn > 0 : unit.arrivalTurn == 0,
                    "save unit is in the wrong arrival list");
            require((pending && unit.hexId == 99999) || hexAt(scenario.map, unit.hexId),
                    "save unit is outside the scenario map");
        }
    }
    for (size_t i = 0; i < seen.size(); ++i) {
        const auto& unit = scenario.roster.units[i];
        require(seen[i] == (unit.hexId != 99999 || unit.arrivalTurn != 0),
                "save roster membership does not match the scenario");
    }
    const BattleState authored = buildBattleState(scenario);
    state.scenarioLevel = authored.scenarioLevel;  // not saved
    state.vpRules = authored.vpRules;              // not saved: the current Civilwar.ini's
    const std::vector<int> orgOf = authoredByRoster(authored, scenario.roster.units.size(), &BattleUnit::orgIdx);
    // Version 3 added attachedorgidx= and defensesthisturn=. An older file takes the
    // scenario's attached org (.UDT f22, before reassignment was available) and no defenses this turn: a mid-half old save loses its counts (port bound).
    if (save.version < 3) {
        const std::vector<int> attachedOf =
            authoredByRoster(authored, scenario.roster.units.size(), &BattleUnit::attachedOrgIdx);
        for (auto& u : state.rosterRecords()) {
            u.attachedOrgIdx = attachedOf[size_t(u.rosterIndex)];
            u.defensesThisTurn = 0;
        }
    }
    resolveLeaderIds(state.leaders, authored.leaders, save.version);
    if (save.version == kFirstSaveFormatVersion) {
        if (state.orgs.empty()) {
            require(state.leaders.size() == authored.leaders.size(),
                    "save without an org table cannot hold minted leaders");
            seedMissingLeaderChain(state, authored, orgOf);
        }
    }
    require(state.orgs.size() == authored.orgs.size(), "save org table does not match the scenario");
    // Load-time facts the save does not hold are the scenario's.
    for (size_t i = 0; i < state.orgs.size(); ++i) state.orgs[i].mintNameSuffix = authored.orgs[i].mintNameSuffix;
    // The saved values stand wherever the file holds them: a homeOrgId a replacement wrote in battle
    // is not the scenario's.
    if (!save.leaderFieldsSaved) defaultStage40Fields(state, authored);

    // 47be27..47be49. Multiple units can share an org. Its last edit must
    // match one of those units, regardless of the roster's iteration order.
    struct OrgEdit {
        bool edited = false;
        bool matched = false;
    };
    std::vector<OrgEdit> edits(state.orgs.size());
    for (const auto& unit : state.rosterRecords()) {
        const size_t row = size_t(unit.rosterIndex);
        require(unit.orgIdx == orgOf[row], "save unit org does not match the scenario");
        if (!unit.nameEdit) continue;
        scenario.roster.units[row].name = *unit.nameEdit;
        if (unit.orgIdx < 0) continue;
        const size_t org = size_t(unit.orgIdx);
        edits[org].edited = true;
        if (state.orgs[org].name == *unit.nameEdit) edits[org].matched = true;
    }
    for (size_t i = 0; i < scenario.roster.leaders.size(); ++i)
        if (state.leaders[i].renamed) scenario.roster.leaders[i].name = state.leaders[i].name;

    for (size_t i = 0; i < state.orgs.size(); ++i) {
        auto expected = withSavedMutables(authored.orgs[i], state.orgs[i]);
        if (edits[i].edited) {
            require(edits[i].matched, "save org name does not match a unit edit");
            expected.name = state.orgs[i].name;
            scenario.roster.orgs[i].name = expected.name;
        }
        require(state.orgs[i] == expected, "save org does not match the scenario");
    }
    for (size_t i = 0; i < authored.leaders.size(); ++i)
        require(state.leaders[i] == withSavedMutables(authored.leaders[i], state.leaders[i]),
                "save leader does not match the scenario");
    for (const auto& [hex, owner] : state.vpOwner) {
        (void)owner;
        require(hexAt(scenario.map, hex) != nullptr, "saved victory hex is outside the scenario map");
    }
    // The live list8 pairs and +0xa4 counters (version 5). An older save has none: its hexes read the map.
    for (const auto& [hex, pair] : state.vpPairs) {
        (void)pair;
        require(hexAt(scenario.map, hex) != nullptr, "saved hex VP is outside the scenario map");
    }
    for (const auto& [hex, count] : state.meleeVpCounts) {
        (void)count;
        require(hexAt(scenario.map, hex) != nullptr, "saved melee VP count is outside the scenario map");
    }
    // Owner byte (#77): .MHX field 7, then the saved entries, then each on-board unit's hex. A save
    // written since the load seed holds every owned hex, so this is the identity on it. An older save
    // holds only stepped and placed hexes; its vacated start hexes read field 7 (pins-77.md §5).
    {
        std::unordered_map<int, int> saved = std::move(state.vpOwner);
        state.vpOwner.clear();
        seedOwnersFromMap(state, scenario.map);
        for (const auto& [hex, owner] : saved) state.vpOwner[hex] = owner;
        stampOccupantOwners(state, scenario.map);
    }
    for (const auto& unit : state.units) {
        const auto& occupants = state.unitsAt(unit.hexId);
        require(occupants.size() <= 2, "saved hex exceeds the stacking limit");
        for (int idx : occupants)
            require(state.units[size_t(idx)].side == state.units[size_t(occupants.front())].side,
                    "saved hex contains opposing units");
    }
    auto unitIndex = [&](int idx) { return idx >= 0 && size_t(idx) < state.units.size(); };
    for (const auto& plan : save.aiPlans) {
        if (!plan) continue;
        require(plan->globalStrategy == 0 || plan->globalStrategy == 1, "invalid saved AI strategy");
        for (const auto& group : plan->groups) {
            for (int idx : group.phase0) require(unitIndex(idx), "invalid saved AI group member");
        }
        for (const auto& order : plan->orders) {
            require(order.action == AiAction::kTerminator || unitIndex(order.unitNum),
                    "invalid saved AI order unit");
            require(order.groupIndex >= -1 &&
                    (order.groupIndex == -1 || size_t(order.groupIndex) < plan->groups.size()),
                    "invalid saved AI order group");
        }
    }
    // Validate the terrain edits against the fresh scenario before publishing the live map.
    require(applyTerrainChanges(scenario.map, tileInfo, state, trans), "saved terrain changes do not match the scenario map");
    StdRng rng(0), aiRng(0);
    require(rng.deserializeState(save.rngState) && aiRng.deserializeState(save.aiRngState),
            "save has missing or invalid random-generator state");

    // Pre-Display saves left pending +0xf4 set even under fog. No pending
    // unit can be discovered by 00434300. Preserve all active discoveries.
    for (BattleUnit& u : state.pendingReinforcements) u.spotted = initiallySpotted(state, u);
    BattleModel model(std::move(scenario), std::move(state));
    model.playerSide = save.playerSide;
    // save.night is not read back: BattleScreen::enter() takes the art from the turn (#146).
    model.selectedUnit = save.selectedUnit;
    return {std::move(model), {save.rngState, save.aiRngState, save.aiPlans, save.displayName}};
}

CampaignRun restoreCampaign(const GameDataPaths& paths, const CampaignSave& saved) {
    return resumeCampaign(loadCampaignFiles(resolveSiblingCaseInsensitive(paths.campaignDir(), saved.cmpFile)),
                          saved);
}

RestoredSave restoreSave(const GameDataPaths& paths, const std::filesystem::path& manifest, const SaveGame& save) {
    std::optional<CampaignRun> campaign;
    if (save.campaign) campaign = restoreCampaign(paths, *save.campaign);
    // Battle 2+ of a campaign (pins-reload §8, §13): the roster is the saved army, not the files.
    ScenarioSet scenario = campaign && campaign->battleNum > 0
                               ? loadCarriedCampaignBattle(paths, manifest, campaign->army)
                               : loadScenarioSet(paths, manifest);
    TransFxTable trans;
    if (!save.state.abatisBuiltHexes.empty() || !save.state.ruinedFortHexes.empty() ||
        !save.state.pontoonEdits.empty())
        trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    RestoredBattle battle = restoreBattle(save, std::move(scenario),
                                          loadTileInfo(paths.spreadDir() / "TILEINFO.TXT"), trans);
    return {std::move(battle), std::move(campaign)};
}

}  // namespace cwg2
