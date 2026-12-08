#include "shell/screens/unit_cycle.h"

#include <algorithm>

namespace cwg2 {

namespace {

// 00449cb0's nine passes per org, one per UNITTYPE.TXT class (Q4; 00449cb0.c lines 25-243): class 4
// ("Infantry HQ") first, then 11, 12, the combined set {7,8,9,10} (one pass, roster order within it),
// then 2, 3, 6, 5, 1. A class outside the list is never queued. re/notes/battlefield.md "SELECTION
// LOGIC -- ANSWERED".
const std::vector<std::vector<int>>& classPriorityGroups() {
    static const std::vector<std::vector<int>> kGroups = {
        {4}, {11}, {12}, {7, 8, 9, 10}, {2}, {3}, {6}, {5}, {1},
    };
    return kGroups;
}

int removedCount(const BattleState& state) {
    return int(std::count_if(state.units.begin(), state.units.end(),
                             [&](const BattleUnit& u) { return state.removedFromRoster(u); }));
}

}  // namespace

std::vector<int> UnitCycle::order(const BattleModel& model, const SpreadTable& unitTypes, int side, int admit) {
    const Roster& roster = model.set.roster;
    const std::vector<UnitRecord>& units = roster.units;
    const int classCol = findColumn(unitTypes, "class");
    std::vector<int> queue;

    // 00449cb0's outer org-table walk also filters on echelon level, chosen by DAT_004ec18c, the
    // scenario's `level=` key (Q3: 00471f80 stores atoi at struct +0x834, 0x4eb958 + 0x834 = 0x4ec18c;
    // BULL1 is 2). The port fixes the walk to Corps level (orgLevel == 0), which is the original's for
    // `level=2` files: the pinned opening selection, "Potomac Army" (the oracle shots' BULL2H unit 1015;
    // BULL1's 1003, attached to Corps-level org 1000, BULL1.ORG row 168, whose divisionOrgId is 99999),
    // matches there. Port bound pending #42: `level=3` files walk Division orgs in the original (Q3, Q6),
    // so their order differs here; membership does not, bar three corpus units (Q7). A side with no
    // Corps-level org has an empty queue, as "no at-start units for this side" does.
    for (const OrgRecord& org : roster.orgs) {
        if (org.side != side || org.orgLevel != 0) continue;

        for (const std::vector<int>& classGroup : classPriorityGroups()) {
            for (size_t i = 0; i < units.size(); ++i) {
                const UnitRecord& u = units[i];
                // The LIVE on-board unit (BattleUnit), not the static roster UnitRecord: a reinforcement
                // that has since arrived passes exactly like an at-start unit, and the roster's own
                // arrivalTurn/movePoints never change (rules/ never writes back to ScenarioSet). nullopt
                // from stateIndexForRoster is "never on the map, or still a pending reinforcement":
                // skipped, as the original reads only on-board records.
                const std::optional<int> stateIdx = model.state.stateIndexForRoster(int(i));
                if (!stateIdx) continue;
                const BattleUnit& bu = model.state.units[size_t(*stateIdx)];
                // Q5 (449d55..449d82): arrival +0x98 < 1 (the live field, zeroed on arrival: orders.md
                // §5c, rules/turn.cpp's arriveReinforcements), MP +0xa0 > 0, side +0xb4 == side. No test
                // of routed state, strength, supply or fog.
                if (bu.arrivalTurn >= 1) continue;
                if (model.state.removedFromRoster(bu)) continue;  // deleted from the original's roster
                if (bu.mp <= 0 && *stateIdx != admit) continue;
                if (bu.side != side) continue;

                const int typeIdx = roster.unitTypeIndex(u);
                const int unitClass = cellIntAt(unitTypes, typeIdx, classCol, -1);
                if (std::find(classGroup.begin(), classGroup.end(), unitClass) == classGroup.end()) continue;

                // 0044a350's org-membership test, Corps-level branch (Q6): the unit's OWN org record's
                // corpsOrgId ancestor equals the candidate corps org's id (self-inclusive, so
                // directly-attached HQ units match their own corps too).
                const int orgIdx = roster.orgIndex(u);
                if (orgIdx < 0 || roster.orgs[size_t(orgIdx)].corpsOrgId != org.id) continue;

                queue.push_back(*stateIdx);
            }
        }
    }
    return queue;
}

void UnitCycle::sync(const BattleModel& model, const SpreadTable& unitTypes, int orderedUnit) {
    const BattleState& state = model.state;
    const int removed = removedCount(state);
    const bool sameHalf = built_ && turn_ == state.turn && side_ == state.currentSide;
    if (sameHalf && removed == removed_) return;
    // A delete mid-attack (0046c670 from the wrappers, Q8) rebuilds before the Attack tail zeroes the
    // attacker's MP (0044d2b0), so the attacker keeps its slot and the tail flags it. The port's attack
    // has zeroed the MP by the time the tail runs, so the unit whose order is closing keeps the slot it
    // had. (Whether the original's attacker still had MP at the delete is not tracked: port bound.)
    const int admit = sameHalf && contains(orderedUnit) ? orderedUnit : -1;
    // DEVIATION (issue pending, Stage 45; deviations.md row 28): every rebuild is for the current
    // player. The original's immediate rout delete (497848) rebuilds for the side of the record that
    // slid into the deleted slot, which can be the enemy's.
    entries_.clear();
    for (const int unitIdx : order(model, unitTypes, state.currentSide, admit)) entries_.push_back({unitIdx, false});
    built_ = true;
    turn_ = state.turn;
    side_ = state.currentSide;
    removed_ = removed;
}

int UnitCycle::find(int unitIdx) const {
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].unitIdx == unitIdx) return int(i);
    return -1;
}

bool UnitCycle::isDone(int unitIdx) const {
    const int at = find(unitIdx);
    return at >= 0 && entries_[size_t(at)].done;
}

void UnitCycle::setDone(int unitIdx, bool done) {
    if (const int at = find(unitIdx); at >= 0) entries_[size_t(at)].done = done;
}

std::optional<int> UnitCycle::pick(std::optional<int> selected, Step step) const {
    const int n = int(entries_.size());
    if (n == 0) return selected;
    const int dir = step == Step::kNext ? 1 : -1;
    int at = selected ? find(*selected) : -1;
    int tries = n - 1;  // the other entries (44a4bb..44a4c7 tests only the done flag, N6)
    if (at < 0) {
        // DEVIATION (issue pending, Stage 45; deviations.md row 27): a selection that is not in the
        // queue, or none, starts from the head of the queue. The original returns -1 (44a475): the
        // caller deselects, and Next, Previous and Skip then find nothing until the player right-clicks
        // a queued unit (N4, N11).
        at = dir > 0 ? n - 1 : 1 % n;  // one step short of the head
        tries = n;
    }
    for (int i = 1; i <= tries; ++i) {
        const Entry& e = entries_[size_t(((at + dir * i) % n + n) % n)];
        if (!e.done) return e.unitIdx;
    }
    return selected;  // every other entry is done: the selection stays, done or not
}

}  // namespace cwg2
