#include "rules/battle_state.h"

#include <algorithm>
#include <stdexcept>

#include "assets/parse_util.h"

namespace cwg2 {

namespace {

constexpr int kOffBoard = 99999;  // .UDT field 12 sentinel (udt.md), same as Placement's

// UnitRecord::raw indices buildBattleState reads directly via
// assets/parse_util.h's rawIntAt (none is yet a typed roster.h column):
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
//    used to read directly for Stage 5's shovel marker (that file's own
//    citation, before Task 6: "a plausible, evidence-grounded guess, not a
//    pinned column"). Task 6 repointed map_renderer.cpp at BattleUnit::dugIn
//    instead of re-reading raw field 26 itself, so this is now the ONLY
//    place the column constant is read -- no more rules/->battle/ layering
//    duplication.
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
    // .UDT col 18 -> roster +0xb0 (roster.h's UnitRecord::formation citation,
    // pinned Stage 7 Task 2 -- corpus-diff 43/43 against the dyntrace
    // pristine-turn-1 vector, cross-verified against the loader's own
    // field-18 write site). Replaces the old always-0 default.
    bu.formation = u.formation;
    // fleeing/fired: no build-time source (see battle_state.h's per-field
    // citations) -- left at their false default-member initializers.
    bu.weaponIdx = roster.weaponIndex(u);
    bu.leaderIdx = roster.leaderIndex(u);
    bu.unitTypeIdx = roster.unitTypeIndex(u);
    bu.arrivalTurn = u.arrivalTurn;

    // Stage 6 Task 10 Commit C: this unit's org's own leader pool, resolved
    // to `state.leaders` indices (battle_state.h's own citation on why this
    // is the replacement-candidate source). -1 ids (unresolved org, or an
    // individual pool entry that doesn't resolve -- e.g. the pool's own
    // 99999 "none" sentinel entries, org.md's own citation) are skipped, not
    // pushed as garbage indices.
    const int orgIdx = roster.orgIndex(u);
    if (orgIdx >= 0) {
        for (int leaderId : roster.orgs[size_t(orgIdx)].leaderPool) {
            const int idx = roster.leaderIndexById(leaderId);
            if (idx >= 0) bu.leaderPoolIdx.push_back(idx);
        }
    }
    return bu;
}

}  // namespace

int unitTypeIdOf(const BattleUnit& unit, const Roster& roster) {
    if (unit.rosterIndex < 0 || size_t(unit.rosterIndex) >= roster.units.size()) return -1;
    return roster.units[size_t(unit.rosterIndex)].unitTypeId;
}

const std::vector<int>& BattleState::unitsAt(int hexId) const {
    static const std::vector<int> kEmpty;
    const auto it = unitsByHex_.find(hexId);
    return it == unitsByHex_.end() ? kEmpty : it->second;
}

std::optional<int> BattleState::stateIndexForRoster(int rosterIndex) const {
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].rosterIndex == rosterIndex) return int(i);
    return std::nullopt;
}

int BattleState::addUnit(BattleUnit unit) {
    const int idx = static_cast<int>(units.size());
    unitsByHex_[unit.hexId].push_back(idx);
    units.push_back(std::move(unit));
    return idx;
}

void BattleState::moveUnit(int unitIdx, int toHexId) {
    BattleUnit& unit = units[size_t(unitIdx)];
    if (unit.hexId == toHexId) return;
    std::vector<int>& fromList = unitsByHex_[unit.hexId];
    fromList.erase(std::remove(fromList.begin(), fromList.end(), unitIdx), fromList.end());
    unit.hexId = toHexId;
    unitsByHex_[toHexId].push_back(unitIdx);
}

void BattleState::evictUnit(int unitIdx) {
    const BattleUnit& unit = units[size_t(unitIdx)];
    std::vector<int>& list = unitsByHex_[unit.hexId];
    list.erase(std::remove(list.begin(), list.end(), unitIdx), list.end());
}

void BattleState::rebuildUnitIndex() {
    unitsByHex_.clear();
    for (size_t i = 0; i < units.size(); ++i) unitsByHex_[units[i].hexId].push_back(int(i));
}

bool BattleState::isValidHexOrder(int hexId, const std::vector<int>& order) const {
    // Same multiset of indices as unitsAt(hexId) currently holds, any
    // order. Compared as sorted copies rather than std::is_permutation so
    // a duplicate entry in `order` (e.g. the same index listed twice) is
    // caught too -- sorted-equal fails on a duplicate the way
    // is_permutation alone would not if `order` also happened to be
    // missing a different index (both wrong, but is_permutation only
    // checks against ONE fixed multiset, this way both sides are
    // normalized identically).
    std::vector<int> current = unitsAt(hexId);
    std::sort(current.begin(), current.end());
    std::vector<int> sortedOrder = order;
    std::sort(sortedOrder.begin(), sortedOrder.end());
    return current == sortedOrder;
}

bool BattleState::applyHexOrder(int hexId, const std::vector<int>& order) {
    if (!isValidHexOrder(hexId, order)) return false;
    unitsByHex_[hexId] = order;
    return true;
}

std::vector<std::pair<int, std::vector<int>>> BattleState::multiOccupantHexOrders() const {
    std::vector<std::pair<int, std::vector<int>>> out;
    for (const auto& [hexId, occupants] : unitsByHex_)
        if (occupants.size() >= 2) out.emplace_back(hexId, occupants);
    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

BattleState buildBattleState(const ScenarioSet& set) {
    BattleState st;
    // Seed the opening side from the scenario's `first_player` (.SCF) rather
    // than defaulting to side 0 -- Antietam and many others open Union
    // (first_player=1). loader_ReadNscScenario (00405080) seeds
    // g_CurrentPlayer = first_player at scenario load (loader.md); currentSide
    // starts EQUAL to firstPlayer so endHalf's alternating flip lands
    // firstPlayer on every turn's first half. firstPlayer itself is the stable
    // source of truth the turn/end-condition machinery keys off (battle_state.h).
    st.firstPlayer = set.info.firstPlayer;
    st.currentSide = set.info.firstPlayer;
    // g_SupplyPoolConfederate/g_SupplyPoolUnion's own INITIAL value (Stage 6
    // dyntrace 2026-07-12, re/notes/orders.md §9's own "RESOLVED" update):
    // a pristine-turn-1 read of both globals against BULL1 gave 10000/40000
    // -- an EXACT match to BULL1.SCF's own `supply=10000,40000` key
    // (scf.md's already-documented, already-parsed `ScenarioInfo::supply`,
    // `[Confed, Union]` per that format's own pinned side convention). The
    // earlier "BOUNDED search, NOT pinned" draft of this citation compared
    // against gameplay.md's 2105 capture -- that number is the pool MID-
    // BATTLE (after real play spent it down via bulk resupply), not the
    // opening value; a red herring, not a contradiction. `set.info.supply`
    // is corpus-guaranteed 2 elements (scf.md's own corpus test) but this
    // degrades to 0/0 rather than throwing if a hand-edited scenario ever
    // ships fewer -- rules/ never throws on malformed-but-plausible input.
    if (set.info.supply.size() >= 2) {
        st.supplyPool[0] = set.info.supply[0];
        st.supplyPool[1] = set.info.supply[1];
    }
    // Stage 6 Task 10: one default LeaderState per .LDR row, same index
    // space Roster::leaderIndex/BattleUnit::leaderIdx already use.
    st.leaders.assign(set.roster.leaders.size(), LeaderState{});
    // Stage 8 W2-D: copy the influence/organization/loyalty triad in from
    // LeaderRecord (battle_state.h's own LeaderState::u6/u7/u8 citation) --
    // health/assigned/side stay runtime-only, but the triad is static .LDR
    // data, copied once here rather than threading the Roster back through
    // every combat.cpp call site.
    for (size_t i = 0; i < set.roster.leaders.size(); ++i) {
        st.leaders[i].u6 = set.roster.leaders[i].u6;
        st.leaders[i].u7 = set.roster.leaders[i].u7;
        st.leaders[i].u8 = set.roster.leaders[i].u8;
    }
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

    // Stamp each LeaderState's side (LeaderRecord has no side column) and its
    // assigned flag from the units that reference it -- the leader-replacement
    // Tier A/B candidate tests need both honest (combat.cpp). A leader named as
    // a unit's leaderIdx is ASSIGNED (it commands, on-board or pending); a
    // leader that only appears in an org leader POOL is a same-side reserve,
    // left UNASSIGNED so it's an eligible replacement. Both on-board and pending
    // units contribute their side to every leader they touch.
    auto stampLeaders = [&](const std::vector<BattleUnit>& us) {
        for (const BattleUnit& bu : us) {
            if (bu.leaderIdx >= 0 && size_t(bu.leaderIdx) < st.leaders.size()) {
                st.leaders[size_t(bu.leaderIdx)].assigned = true;
                st.leaders[size_t(bu.leaderIdx)].side = bu.side;
            }
            for (int p : bu.leaderPoolIdx)
                if (p >= 0 && size_t(p) < st.leaders.size()) st.leaders[size_t(p)].side = bu.side;
        }
    };
    stampLeaders(st.units);
    stampLeaders(st.pendingReinforcements);
    return st;
}

}  // namespace cwg2
