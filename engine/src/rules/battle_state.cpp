#include "rules/battle_state.h"

#include <stdexcept>

#include "assets/parse_util.h"

namespace cwg2 {

namespace {

constexpr int kOffBoard = 99999;  // .UDT field 12 sentinel (udt.md), same as Placement's

// Best-effort read of a raw .UDT field: UnitRecord::raw is corpus-sized at 35
// in real data, but a synthetic test fixture is free to supply fewer columns
// -- out-of-range degrades to `fallback` rather than throwing. Mirrors
// battle/map_renderer.cpp's identical rawIntAt (can't reuse it directly:
// rules/ must not depend on battle/, cwg2_rules links PUBLIC cwg2_gamedata
// only -- see this file's "no render/SDL/ui" layering rule).
int rawIntAt(const std::vector<std::string>& raw, size_t index, int fallback) {
    if (index >= raw.size()) return fallback;
    return parseIntLenient(raw[index]);
}

// UnitRecord::raw indices buildBattleState reads directly (none is yet a
// typed roster.h column):
//  - 9/10/11 complete the five-stat cluster (cols 7/8 are already typed as
//    UnitRecord::u7/u8) -- roster +0x7c/+0x84/+0x88, combat.md "Dyntrace
//    2026-07-11".
//  - 14 is the initial supply count (udt.md field 14/`u14`, "record +0x9c").
//    No consumer was known before this stage's dyntrace named +0x9c as SP;
//    the field-14-is-the-source connection was inferred here at
//    implementation time (same offset, matching value range) and
//    corpus-diff-verified 43/43 exact at spec review (combat.md's Dyntrace
//    2026-07-11 section, "RESOLVED, Stage 6 Task 5 spec review").
//  - 26 is the SAME tentative dugInFlags candidate battle/map_renderer.cpp
//    already reads for Stage 5's shovel marker (that file's own citation:
//    "a plausible, evidence-grounded guess, not a pinned column"); reused
//    here rather than re-guessed. Duplicated across the two files only
//    because of the rules/->battle/ layering direction -- Task 6 repoints
//    map_renderer.cpp at BattleUnit::dugIn directly and this duplication
//    collapses.
constexpr size_t kStat9Field = 9;
constexpr size_t kStat10Field = 10;
constexpr size_t kStat11Field = 11;
constexpr size_t kSupplyField = 14;
constexpr size_t kDugInFlagsField = 26;

BattleUnit makeBattleUnit(const UnitRecord& u, const Roster& roster, int rosterIndex) {
    BattleUnit bu;
    bu.rosterIndex = rosterIndex;
    bu.side = u.side;
    bu.stat7 = u.u7;
    bu.stat8 = u.u8;
    bu.stat9 = rawIntAt(u.raw, kStat9Field, 0);
    bu.stat10 = rawIntAt(u.raw, kStat10Field, 0);
    bu.stat11 = rawIntAt(u.raw, kStat11Field, 0);
    bu.hexId = u.hexId;
    bu.supply = rawIntAt(u.raw, kSupplyField, 0);
    bu.mp = u.movePoints;
    bu.origMen = u.origMen;
    bu.men = u.men;
    bu.dugIn = rawIntAt(u.raw, kDugInFlagsField, 0) != 0;
    // formation/fleeing/fired: no build-time source (see battle_state.h's
    // per-field citations) -- left at their zero/false default-member
    // initializers.
    bu.weaponIdx = roster.weaponIndex(u);
    bu.leaderIdx = roster.leaderIndex(u);
    bu.unitTypeIdx = roster.unitTypeIndex(u);
    return bu;
}

}  // namespace

const std::vector<int>& BattleState::unitsAt(int hexId) const {
    static const std::vector<int> kEmpty;
    const auto it = unitsByHex_.find(hexId);
    return it == unitsByHex_.end() ? kEmpty : it->second;
}

BattleState buildBattleState(const ScenarioSet& set) {
    BattleState st;
    const std::vector<UnitRecord>& units = set.roster.units;
    for (size_t i = 0; i < units.size(); ++i) {
        const UnitRecord& u = units[i];
        // Same three-way split game_set.h's Placement doc comment already
        // documents: at-start (placed), reinforcement (arrivalTurn > 0), or
        // permanently off-board (hexId==99999 && arrivalTurn==0, absent from
        // both vectors, same as Placement drops it from every hex).
        if (u.hexId == kOffBoard || u.arrivalTurn != 0) {
            if (u.arrivalTurn != 0)
                st.pendingReinforcements.push_back(makeBattleUnit(u, set.roster, int(i)));
            continue;
        }
        std::vector<int>& occupants = st.unitsByHex_[u.hexId];
        if (occupants.size() >= 2)
            throw std::runtime_error(
                "buildBattleState: hex " + std::to_string(u.hexId) +
                " holds more than 2 units at scenario start (unit id " + std::to_string(u.id) +
                " is the third) -- 00405ff0's load-time \"Too many units per hex\" cap "
                "(orders.md; distinct from the runtime reachability gate)");
        occupants.push_back(int(st.units.size()));
        st.units.push_back(makeBattleUnit(u, set.roster, int(i)));
    }
    return st;
}

}  // namespace cwg2
