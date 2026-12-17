#include "battle/battle_names.h"

#include "battle/battle_model.h"
#include "rules/combat.h"

namespace cwg2 {
namespace {

// 47be60 and 47bdad use the attached commander on either panel. The enemy
// panel's portrait may still show the unit's own officer (44b7a0).
std::optional<int> nameLeader(const BattleState& state, int unitIdx) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return std::nullopt;
    const int idx = unitLeaderRecordIdx(state, state.units[size_t(unitIdx)], LeaderPick::kAttachedAlways);
    if (idx < 0 || size_t(idx) >= state.leaders.size()) return std::nullopt;
    return idx;
}

}  // namespace

std::optional<std::string> battleLeaderName(const BattleModel& model, int unitIdx) {
    const auto idx = nameLeader(model.state, unitIdx);
    if (!idx) return std::nullopt;
    const auto& records = model.set.roster.leaders;
    return size_t(*idx) < records.size() ? records[size_t(*idx)].name : model.state.leaders[size_t(*idx)].name;
}

bool renameBattleLeader(BattleModel& model, int unitIdx, const std::string& name) {
    const auto idx = nameLeader(model.state, unitIdx);
    if (!idx) return false;
    auto& leader = model.state.leaders[size_t(*idx)];
    leader.name = name.substr(0, kLeaderNameLimit);
    leader.renamed = true;
    auto& records = model.set.roster.leaders;
    if (size_t(*idx) < records.size()) records[size_t(*idx)].name = leader.name;
    return true;
}

std::optional<std::string> battleUnitName(const BattleModel& model, int unitIdx) {
    if (unitIdx < 0 || size_t(unitIdx) >= model.state.units.size()) return std::nullopt;
    const auto* record = unitRecordOf(model.state.units[size_t(unitIdx)], model.set.roster);
    if (!record) return std::nullopt;
    return record->name;
}

bool renameBattleUnit(BattleModel& model, int unitIdx, const std::string& name) {
    if (!battleUnitName(model, unitIdx)) return false;
    auto& unit = model.state.units[size_t(unitIdx)];
    auto& roster = model.set.roster;
    unit.nameEdit = name.substr(0, kUnitNameLimit);
    roster.units[size_t(unit.rosterIndex)].name = *unit.nameEdit;
    // 47be27..47be49 copies the unit's name to its own org, even when
    // carrying a superior officer. A missing org leaves only the unit write.
    if (unit.orgIdx >= 0 && size_t(unit.orgIdx) < model.state.orgs.size()) {
        model.state.orgs[size_t(unit.orgIdx)].name = *unit.nameEdit;
        if (size_t(unit.orgIdx) < roster.orgs.size()) roster.orgs[size_t(unit.orgIdx)].name = *unit.nameEdit;
    }
    return true;
}

}  // namespace cwg2
