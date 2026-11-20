#include "rules/battle_state.h"

#include <algorithm>
#include <stdexcept>
#include <unordered_map>

#include "assets/parse_util.h"
#include "gamedata/branch_rank.h"

namespace cwg2 {

namespace {

constexpr int kOffBoard = 99999;  // .UDT field 12 sentinel (udt.md), same as Placement's

// Untyped .UDT columns: stats map to roster +0x7c/+0x84/+0x88;
// supply maps to +0x9c (oracle 43/43 matches, combat.md "Dyntrace
// 2026-07-11"). Column 26 remains a tentative initial dug-in source.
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
    // .UDT column 18 -> roster +0xb0; loader and oracle agree (43/43).
    bu.formation = u.formation;
    // fleeing/fired: no build-time source (see battle_state.h's per-field
    // citations) -- left at their false default-member initializers.
    bu.weaponIdx = roster.weaponIndex(u);
    // First-match join; 00408b70's unit pass (408c92..408caf) takes the last match, but no
    // shipped unit names a duplicated .LDR id.
    bu.leaderIdx = roster.leaderIndex(u);
    bu.unitTypeIdx = roster.unitTypeIndex(u);
    bu.arrivalTurn = u.arrivalTurn;

    // The unit's own org (roster +0x08), and a per-unit copy of that org's
    // replacement-leader pool; unresolved ids, including the .ORG 99999
    // sentinel (org.md), are skipped.
    bu.orgIdx = roster.orgIndex(u);
    if (bu.orgIdx >= 0) {
        for (int leaderId : roster.orgs[size_t(bu.orgIdx)].leaderPool) {
            const int idx = roster.leaderIndexById(leaderId);
            if (idx >= 0) bu.leaderPoolIdx.push_back(idx);
        }
    }
    return bu;
}

// The org facts the leader chain reads, copied once (00408b70 resolution, 004a11e0
// BRANCH/RANK indices). hasUnit marks orgs a roster unit names in .UDT f1 or f22.
std::vector<OrgState> makeOrgStates(const ScenarioSet& set) {
    const Roster& roster = set.roster;
    std::vector<bool> hasUnit(roster.orgs.size(), false);
    for (const UnitRecord& u : roster.units)
        for (const int orgIdx : {roster.orgIndex(u), roster.orgIndexById(u.attachedOrgId)})
            if (orgIdx >= 0) hasUnit[size_t(orgIdx)] = true;

    // 00408b70's org pass compares every leader against the commander (408d3e), f18
    // (408d60) and pool ids (408d93) with no break (back-edge 408dc5), so a duplicated
    // .LDR id resolves to its LAST row. 99999 and unknown ids give -1.
    std::unordered_map<int, int> lastLeaderRow;
    for (size_t i = 0; i < roster.leaders.size(); ++i) lastLeaderRow[roster.leaders[i].id] = int(i);
    const auto leaderRow = [&](int leaderId) {
        const auto it = lastLeaderRow.find(leaderId);
        return it == lastLeaderRow.end() ? -1 : it->second;
    };

    std::vector<OrgState> out;
    out.reserve(roster.orgs.size());
    for (size_t i = 0; i < roster.orgs.size(); ++i) {
        const OrgRecord& o = roster.orgs[i];
        OrgState s;
        s.id = o.id;
        s.side = o.side;
        s.level = o.orgLevel;
        s.ancestorIds = {o.corpsOrgId, o.divisionOrgId, o.brigadeOrgId};
        s.branchId = roster.branchIdOfUnitType(o.parentOrgId);  // f3 is the unit-type id (org.md)
        s.hasUnit = hasUnit[i];
        s.u18LeaderIdx = leaderRow(o.u18);
        s.commanderIdx = leaderRow(o.leaderId);
        for (size_t k = 0; k < s.poolIdx.size() && k < o.leaderPool.size(); ++k)
            s.poolIdx[k] = leaderRow(o.leaderPool[k]);
        const int row = set.branches.indexOfId(s.branchId);
        const bool echelon = s.level >= 0 && s.level <= 3 && (s.side == 0 || s.side == 1);
        if (row >= 0 && echelon) {
            const BranchRow& b = set.branches.rows[size_t(row)];
            for (int side = 0; side < 2; ++side) {
                const size_t slot = size_t(branchEchelonSlot(side, s.level));
                s.bandMaxRankIdx[size_t(side)] = set.ranks.indexOfId(b.maxRankId[slot]);
                s.bandMinRankIdx[size_t(side)] = set.ranks.indexOfId(b.minRankId[slot]);
            }
            s.mintRankId = b.minRankId[size_t(branchEchelonSlot(s.side, s.level))];
        }
        out.push_back(s);
    }
    return out;
}

}  // namespace

int unitTypeIdOf(const BattleUnit& unit, const Roster& roster) {
    if (unit.rosterIndex < 0 || size_t(unit.rosterIndex) >= roster.units.size()) return -1;
    return roster.units[size_t(unit.rosterIndex)].unitTypeId;
}

int unitFullMp(const BattleUnit& unit, const SpreadTable& unitTypes) {
    return cellIntAt(unitTypes, unit.unitTypeIdx, findColumn(unitTypes, "MP"), unit.mp);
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
    if (occupiesBoard(unit)) unitsByHex_[unit.hexId].push_back(idx);
    units.push_back(std::move(unit));
    return idx;
}

void BattleState::moveUnit(int unitIdx, int toHexId) {
    BattleUnit& unit = units[size_t(unitIdx)];
    if (unit.hexId == toHexId) return;
    evictUnit(unitIdx);
    unit.hexId = toHexId;
    if (occupiesBoard(unit)) unitsByHex_[toHexId].push_back(unitIdx);
}

void BattleState::evictUnit(int unitIdx) {
    const BattleUnit& unit = units[size_t(unitIdx)];
    const auto it = unitsByHex_.find(unit.hexId);
    if (it == unitsByHex_.end()) return;
    std::vector<int>& list = it->second;
    list.erase(std::remove(list.begin(), list.end(), unitIdx), list.end());
    if (list.empty()) unitsByHex_.erase(it);
}

void BattleState::rebuildUnitIndex() {
    unitsByHex_.clear();
    for (size_t i = 0; i < units.size(); ++i)
        if (occupiesBoard(units[i])) unitsByHex_[units[i].hexId].push_back(int(i));
}

bool BattleState::hasValidUnitIndex() const {
    std::vector<bool> seen(units.size());
    for (const auto& [hex, occupants] : unitsByHex_) {
        if (occupants.empty()) return false;
        for (int idx : occupants) {
            if (idx < 0 || size_t(idx) >= units.size() || seen[size_t(idx)]) return false;
            const auto& unit = units[size_t(idx)];
            if (!occupiesBoard(unit) || unit.hexId != hex) return false;
            seen[size_t(idx)] = true;
        }
    }
    for (size_t i = 0; i < units.size(); ++i)
        if (seen[i] != occupiesBoard(units[i])) return false;
    return true;
}

bool BattleState::isValidHexOrder(int hexId, const std::vector<int>& order) const {
    // Exact multiset equality rejects missing, extra and duplicate slots.
    std::vector<int> current = unitsAt(hexId);
    std::sort(current.begin(), current.end());
    std::vector<int> sortedOrder = order;
    std::sort(sortedOrder.begin(), sortedOrder.end());
    return current == sortedOrder;
}

bool BattleState::applyHexOrder(int hexId, const std::vector<int>& order) {
    if (!isValidHexOrder(hexId, order)) return false;
    if (order.empty()) unitsByHex_.erase(hexId);
    else unitsByHex_[hexId] = order;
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
    // 00405080 initializes g_CurrentPlayer from .SCF first_player (loader.md).
    // Keep the opening side stable while currentSide alternates each half.
    st.firstPlayer = set.info.firstPlayer;
    st.currentSide = set.info.firstPlayer;
    // Initial pools match .SCF supply in [Confederate, Union] order:
    // oracle BULL1 10000/40000 (orders.md §9). Missing values leave 0/0.
    if (set.info.supply.size() >= 2) {
        st.supplyPool[0] = set.info.supply[0];
        st.supplyPool[1] = set.info.supply[1];
    }
    // Per-side morale pool seed (battle_state.h's own moralePool citation,
    // Stage 10 Task 7/8 pin): mirrors .SCF/.SAF `morale=[int,int]` in the
    // same [Confederate, Union] order as supply above. Missing/short values
    // leave 0/0 -- disclosed, though Task 7's own corpus check found all 213
    // shipped .SCF files carry `morale=` with exactly 2 fields, so this never
    // fires on real content.
    if (set.info.morale.size() >= 2) {
        st.moralePool[0] = set.info.morale[0];
        st.moralePool[1] = set.info.morale[1];
    }
    // Leader state shares the .LDR row index space.
    st.leaders.assign(set.roster.leaders.size(), LeaderState{});
    // Copy the static .LDR columns the combat rules and the leader chain read.
    for (size_t i = 0; i < set.roster.leaders.size(); ++i) {
        const LeaderRecord& l = set.roster.leaders[i];
        LeaderState& s = st.leaders[i];
        s.health = l.health;
        s.side = l.side;
        s.u6 = l.u6;
        s.u7 = l.u7;
        s.u8 = l.u8;
        s.branchId = l.branchId;
        s.rankId = l.rankId;
        s.rankIdx = set.ranks.indexOfId(l.rankId);
        s.outOfAction = l.outOfAction;
    }
    st.orgs = makeOrgStates(set);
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
        const BattleUnit unit = makeBattleUnit(u, set.roster, int(i));
        if (BattleState::occupiesBoard(unit) && st.unitsAt(u.hexId).size() >= 2)
            throw std::runtime_error(
                "buildBattleState: hex " + std::to_string(u.hexId) +
                " holds more than 2 units at scenario start (unit id " + std::to_string(u.id) +
                " is the third) -- 00405ff0's load-time \"Too many units per hex\" cap "
                "(orders.md; distinct from the runtime reachability gate)");
        st.addUnit(unit);
    }

    // Mark the leaders a unit names (on-board or pending) as ASSIGNED, the flag
    // the leader-replacement candidate tests in combat.cpp read; a leader that
    // only appears in an org pool stays unassigned, an eligible replacement.
    // Side comes from .LDR f3 above.
    auto stampLeaders = [&](const std::vector<BattleUnit>& us) {
        for (const BattleUnit& bu : us)
            if (bu.leaderIdx >= 0 && size_t(bu.leaderIdx) < st.leaders.size())
                st.leaders[size_t(bu.leaderIdx)].assigned = true;
    };
    stampLeaders(st.units);
    stampLeaders(st.pendingReinforcements);
    return st;
}

void awardVp(BattleState& state, int side, int n) {
    state.vpAccrued[size_t(side)] += n;
    state.vpHexValue[size_t(side)] += n;
}

}  // namespace cwg2
