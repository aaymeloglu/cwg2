#include "shell/battle_restore.h"

#include <stdexcept>
#include <vector>

#include "assets/parse_util.h"
#include "rules/movement.h"
#include "rules/rng.h"

namespace cwg2 {

RestoredBattle restoreBattle(const SaveGame& save, ScenarioSet scenario) {
    validateSaveState(save);
    auto require = [](bool valid, const char* message) {
        if (!valid) throw std::runtime_error(message);
    };
    const BattleState& state = save.state;
    require(state.firstPlayer == scenario.info.firstPlayer, "save does not match the scenario's opening side");
    require(state.leaders.size() == scenario.roster.leaders.size(), "save leader table does not match the scenario");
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

    BattleModel model(std::move(scenario), state);
    model.playerSide = save.playerSide;
    model.night = save.night;
    model.selectedUnit = save.selectedUnit;
    model.aiControlled = save.aiControlled;
    return {std::move(model), {save.rngState, save.aiRngState, save.aiPlans, save.displayName}};
}


}  // namespace cwg2
