#pragma once

#include <optional>
#include <vector>

#include "battle/battle_model.h"
#include "gamedata/spread.h"

namespace cwg2 {

// The original's per-half unit queue (0x5863e0, count 0x58f080; re/notes/stage45-pins-unit-cycling.md):
// the acting side's on-board units that had MP left when it was built, in org, class, roster order, each
// with a done flag. Select Next / Previous / Skip walk it. Shell state, never saved: a load rebuilds it
// (40c4dd).
class UnitCycle {
public:
    struct Entry {
        int unitIdx = -1;  // BattleState::units index (the original stores the roster index)
        bool done = false;
    };
    enum class Step { kNext, kPrevious };

    // 00449cb0(side)'s walk (Q3..Q6): `state.units` indices in queue order. `admit`, when not -1, passes
    // the MP test whatever its MP (sync's kill rebuild).
    static std::vector<int> order(const BattleModel& model, const SpreadTable& unitTypes, int side, int admit = -1);

    // Builds the queue for the current player when the half changed or a unit left the roster since the
    // last build (Q8's half start and 0046c670 sites), clearing every done flag (Q2). Membership is fixed
    // at the build (N6): nothing else rebuilds. `orderedUnit` is the unit whose order is closing, or -1.
    void sync(const BattleModel& model, const SpreadTable& unitTypes, int orderedUnit = -1);
    // Forgets the queue, so the next sync builds (a load, a new battle).
    void reset() { *this = UnitCycle{}; }

    std::optional<int> front() const {
        return entries_.empty() ? std::nullopt : std::optional<int>(entries_.front().unitIdx);
    }
    // 0044a3e0 / 0044a540 (N4, N5): from `selected`, step with wrap over the other entries to the first
    // not flagged done; none leaves `selected`.
    std::optional<int> pick(std::optional<int> selected, Step step) const;

    bool contains(int unitIdx) const { return find(unitIdx) >= 0; }
    bool isDone(int unitIdx) const;
    // 0044a630 / Skip set the flag, Undo clears it (Q9). Nothing for a unit outside the queue.
    void setDone(int unitIdx, bool done);
    const std::vector<Entry>& entries() const { return entries_; }

private:
    int find(int unitIdx) const;

    std::vector<Entry> entries_;
    // What the last build saw: the half and the number of units off the roster.
    bool built_ = false;
    int turn_ = 0;
    int side_ = 0;
    int removed_ = 0;
};

}  // namespace cwg2
