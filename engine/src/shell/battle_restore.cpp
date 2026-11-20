#include "shell/battle_restore.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <vector>

#include "assets/parse_util.h"
#include "rules/leader_replacement.h"
#include "rules/movement.h"
#include "rules/rng.h"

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
// Leader: health (00462b80), +0x90 (00462cf0), the assigned flag and the influence cluster.
LeaderState withSavedMutables(LeaderState authored, const LeaderState& saved) {
    authored.health = saved.health;
    authored.assigned = saved.assigned;
    authored.outOfAction = saved.outOfAction;
    authored.u6 = saved.u6;
    authored.u7 = saved.u7;
    authored.u8 = saved.u8;
    return authored;
}

// A save written before leader ids were stored has none (the parser leaves kNoneId):
// every authored row takes the scenario's id and every minted row the id 0041de30 gave
// it, replayed in append order.
void fillMissingLeaderIds(std::vector<LeaderState>& leaders, const std::vector<LeaderState>& authored) {
    for (size_t i = 0; i < leaders.size(); ++i) {
        if (leaders[i].id != kNoneId) continue;
        leaders[i].id = i < authored.size() ? authored[i].id
                                            : nextMintedLeaderId(std::span(leaders).first(i), leaders[i].side);
    }
}

// Unit roster index -> the org buildBattleState resolved for it.
std::vector<int> authoredOrgByRoster(const BattleState& authored, size_t rosterUnits) {
    std::vector<int> out(rosterUnits, -1);
    for (const auto* units : {&authored.units, &authored.pendingReinforcements})
        for (const auto& u : *units)
            if (u.rosterIndex >= 0 && size_t(u.rosterIndex) < out.size()) out[size_t(u.rosterIndex)] = u.orgIdx;
    return out;
}

// A version-1 save without [org N] sections predates the org table (docs/formats/sav.md).
// Seeding overwrites the org table, every unit's orgIdx and every authored leader's
// side, branchId, rankId, rankIdx and outOfAction with the scenario's values, which no
// earlier writer changed. Health is re-based: the old port started every leader at 100,
// so the damage taken (100 - saved) is applied to the .LDR f10 start, floored at 0. Each
// leader's assigned flag and u6/u7/u8 are kept.
// The trigger infers an old file from an empty org table, so an old save of a scenario
// with no .ORG rows is not seeded and is rejected if the scenario has leaders; no
// shipped scenario lacks .ORG rows.
void seedMissingLeaderChain(BattleState& state, const BattleState& authored, const std::vector<int>& orgOf) {
    state.orgs = authored.orgs;
    for (auto* units : {&state.units, &state.pendingReinforcements})
        for (auto& u : *units) u.orgIdx = orgOf[size_t(u.rosterIndex)];
    for (size_t i = 0; i < authored.leaders.size(); ++i) {
        state.leaders[i].side = authored.leaders[i].side;
        state.leaders[i].branchId = authored.leaders[i].branchId;
        state.leaders[i].rankId = authored.leaders[i].rankId;
        state.leaders[i].rankIdx = authored.leaders[i].rankIdx;
        state.leaders[i].outOfAction = authored.leaders[i].outOfAction;
        state.leaders[i].health = std::max(0, authored.leaders[i].health - (100 - state.leaders[i].health));
    }
}

}  // namespace

RestoredBattle restoreBattle(const SaveGame& save, ScenarioSet scenario) {
    validateSaveState(save);
    auto require = [](bool valid, const char* message) {
        if (!valid) throw std::runtime_error(message);
    };
    BattleState state = save.state;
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
            require(unit.rosterIndex >= 0 && size_t(unit.rosterIndex) < seen.size(),
                    "save unit references an absent roster entry");
            require(!seen[size_t(unit.rosterIndex)], "duplicate saved roster entry");
            seen[size_t(unit.rosterIndex)] = true;
            const auto& authored = scenario.roster.units[size_t(unit.rosterIndex)];
            require(unit.side == authored.side, "save unit side does not match its roster");
            // These joins are immutable in the current port. Leader assignment
            // changes during combat and is validated by bounds instead.
            require(unit.unitTypeIdx == scenario.roster.unitTypeIndex(authored) &&
                    unit.weaponIdx == scenario.roster.weaponIndex(authored),
                    "save unit type or weapon does not match the scenario tables");
            require(unit.leaderIdx >= -1 &&
                    (unit.leaderIdx == -1 || size_t(unit.leaderIdx) < state.leaders.size()),
                    "save unit references an absent leader");
            for (int idx : unit.leaderPoolIdx)
                require(idx >= 0 && size_t(idx) < state.leaders.size(), "invalid saved leader pool");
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
    const std::vector<int> orgOf = authoredOrgByRoster(authored, scenario.roster.units.size());
    fillMissingLeaderIds(state.leaders, authored.leaders);
    if (state.orgs.empty() && !authored.orgs.empty()) {
        require(state.leaders.size() == authored.leaders.size(),
                "save without an org table cannot hold minted leaders");
        seedMissingLeaderChain(state, authored, orgOf);
    }
    require(state.orgs.size() == authored.orgs.size(), "save org table does not match the scenario");
    for (size_t i = 0; i < state.orgs.size(); ++i)
        require(state.orgs[i] == withSavedMutables(authored.orgs[i], state.orgs[i]),
                "save org does not match the scenario");
    for (size_t i = 0; i < authored.leaders.size(); ++i)
        require(state.leaders[i] == withSavedMutables(authored.leaders[i], state.leaders[i]),
                "save leader does not match the scenario");
    for (const auto* units : {&state.units, &state.pendingReinforcements})
        for (const auto& unit : *units)
            require(unit.orgIdx == orgOf[size_t(unit.rosterIndex)], "save unit org does not match the scenario");
    for (const auto& [hex, owner] : state.vpOwner) {
        (void)owner;
        require(hexAt(scenario.map, hex) != nullptr, "saved victory hex is outside the scenario map");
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
    StdRng rng(0), aiRng(0);
    require(rng.deserializeState(save.rngState) && aiRng.deserializeState(save.aiRngState),
            "save has missing or invalid random-generator state");

    BattleModel model(std::move(scenario), std::move(state));
    model.playerSide = save.playerSide;
    model.night = save.night;
    model.selectedUnit = save.selectedUnit;
    model.aiControlled = save.aiControlled;
    return {std::move(model), {save.rngState, save.aiRngState, save.aiPlans, save.displayName}};
}


}  // namespace cwg2
