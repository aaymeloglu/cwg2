#include "shell/screens/unit_cycle.h"

#include <algorithm>

#include "rules/turn.h"

namespace cwg2 {

namespace {

int removedCount(const BattleState& state) {
    return int(std::count_if(state.units.begin(), state.units.end(),
                             [&](const BattleUnit& u) { return state.removedFromRoster(u); }));
}

}  // namespace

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
    // DEVIATION (#240; deviations.md row 28): every rebuild is for the current
    // player. The original's immediate rout delete (497848) rebuilds for the side of the record that
    // slid into the deleted slot, which can be the enemy's.
    entries_.clear();
    for (const int unitIdx : unitSelectionOrder(state, unitTypes, admit)) entries_.push_back({unitIdx, false});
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
        // DEVIATION (#239; deviations.md row 27): a selection that is not in the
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
