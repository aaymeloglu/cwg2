#include "rules/battle_state.h"

#include <algorithm>
#include <stdexcept>

#include "assets/parse_util.h"
#include "gamedata/branch_rank.h"
#include "rules/combat_basics.h"  // unitClassOf
#include "rules/movement.h"
#include "rules/rout_flight.h"

namespace cwg2 {

namespace {

constexpr int kOffBoard = 99999;  // .UDT field 12 sentinel (udt.md), same as Placement's

// Untyped .UDT columns: stats map to roster +0x7c/+0x84/+0x88;
// supply maps to +0x9c (oracle 43/43 matches, combat.md "Dyntrace
// 2026-07-11"). Column 25 seeds dug-in +0xd0 (00405ff0 case 0x19, 40633c; #205): BULL1's
// Boone's Sharpshooters has f25 = 1 and the oracle's +0xd0 = 1 at turn 1. Column 26 is the
// combat counter +0xd4 (case 0x1a, 40634a).
constexpr size_t kStat9Field = 9;
constexpr size_t kStat10Field = 10;
constexpr size_t kStat11Field = 11;
constexpr size_t kSupplyField = 14;
constexpr size_t kDugInFlagsField = 25;
constexpr size_t kCombatCounterField = 26;
// The rout flight's persistent state (pins-rout-target.md headline 1): 00405ff0 stores f30 at +0xe4 and
// f34 at +0xe8, then clamps both after the row parse (decomp: piVar6 = rec+0x90, [0x15] and [0x16]).
constexpr size_t kFleeModeField = 30;
constexpr size_t kFleeTargetField = 34;

// +0xe4: a mode outside 0..2 loads as 0.
int loadedFleeMode(int raw) { return raw >= 0 && raw <= 2 ? raw : 0; }
// +0xe8: a hex outside 0..9999 loads as 99999 (no target).
int loadedFleeTarget(int raw) { return raw >= 0 && raw <= 9999 ? raw : kNoFleeTarget; }

BattleUnit makeBattleUnit(const UnitRecord& u, const Roster& roster, int rosterIndex) {
    BattleUnit bu;
    bu.rosterIndex = rosterIndex;
    bu.side = u.side;
    bu.stat7 = u.u7;
    bu.stat8 = u.u8;
    bu.stat9 = rawIntAt(u.raw, kStat9Field, 0);
    // The typed columns when set (the loader and the reload's 004ad3b0 copy), else `raw`.
    bu.stat10 = u.stat10.value_or(rawIntAt(u.raw, kStat10Field, 0));
    bu.stat11 = u.stat11.value_or(rawIntAt(u.raw, kStat11Field, 0));
    bu.hexId = u.hexId;
    bu.supply = u.supply.value_or(rawIntAt(u.raw, kSupplyField, 0));
    bu.mp = u.movePoints;
    bu.origMen = u.origMen;
    bu.men = u.men;
    bu.dugIn = rawIntAt(u.raw, kDugInFlagsField, 0) != 0;
    // 40634a stores the atoi as is (bytes): it is the field's only write in 00405ff0, and no later check
    // reads it there (decomp piVar6[0x11]). The 0..40 clamp is the .ORG f23 loader's (00406580). Every
    // shipped row is 0 (pin PG §1.5).
    bu.combatCounter = rawIntAt(u.raw, kCombatCounterField, 0);
    bu.menAtStart = bu.men;  // port-only: the start of growth's loss ratio (DEVIATION #206)
    // .UDT column 18 -> roster +0xb0; loader and oracle agree (43/43).
    bu.formation = u.formation;
    bu.fleeMode = loadedFleeMode(rawIntAt(u.raw, kFleeModeField, 0));
    bu.fleeTargetHexId = loadedFleeTarget(rawIntAt(u.raw, kFleeTargetField, kNoFleeTarget));
    // fired: no build-time source (battle_state.h) -- left at its false default.
    bu.weaponIdx = roster.weaponIndex(u);
    bu.leaderIdx = roster.leaderIndex(u);
    bu.unitTypeIdx = roster.unitTypeIndex(u);
    bu.arrivalTurn = u.arrivalTurn;

    // The unit's own org (roster +0x08).
    bu.orgIdx = roster.orgIndex(u);
    // The attached org (roster +0xc0 -> +0xc4, 00408b70); 99999 and unknown ids give -1.
    bu.attachedOrgIdx = roster.orgIndexById(u.attachedOrgId);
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

    // Commander, f18 and pool ids join by last match (Roster::leaderIndexById); 99999
    // and unknown ids give -1.
    const auto leaderRow = [&](int leaderId) { return roster.leaderIndexById(leaderId); };

    std::vector<OrgState> out;
    out.reserve(roster.orgs.size());
    for (size_t i = 0; i < roster.orgs.size(); ++i) {
        const OrgRecord& o = roster.orgs[i];
        OrgState s;
        s.id = o.id;
        s.name = o.name;
        s.side = o.side;
        s.level = o.orgLevel;
        s.ancestorIds = {o.corpsOrgId, o.divisionOrgId, o.brigadeOrgId};
        // f3 read as a unit-type id; a parent-org id resolves to -1.
        s.branchId = roster.branchIdOfUnitType(o.unitTypeId);
        s.hasUnit = hasUnit[i];
        s.u18LeaderIdx = leaderRow(o.u18);
        s.commanderIdx = leaderRow(o.leaderId);
        for (size_t k = 0; k < s.poolIdx.size() && k < o.leaderPool.size(); ++k)
            s.poolIdx[k] = leaderRow(o.leaderPool[k]);
        const int row = set.branches.indexOfId(s.branchId);
        const bool echelon = s.level >= 0 && s.level < kOrgLevels && (s.side == 0 || s.side == 1);
        if (row >= 0 && echelon) {
            const BranchRow& b = set.branches.rows[size_t(row)];
            for (int side = 0; side < 2; ++side) {
                const size_t slot = branchEchelonSlot(side, s.level);
                s.bandMaxRankIdx[size_t(side)] = set.ranks.indexOfId(b.maxRankId[slot]);
                s.bandMinRankIdx[size_t(side)] = set.ranks.indexOfId(b.minRankId[slot]);
            }
            s.mintRankId = b.minRankId[branchEchelonSlot(s.side, s.level)];
            if (size_t(2 + s.level) < b.raw.size()) s.mintNameSuffix = b.raw[size_t(2 + s.level)];
        }
        out.push_back(s);
    }
    return out;
}

}  // namespace

const UnitRecord* unitRecordOf(const BattleUnit& unit, const Roster& roster) {
    if (unit.rosterIndex < 0 || size_t(unit.rosterIndex) >= roster.units.size()) return nullptr;
    return &roster.units[size_t(unit.rosterIndex)];
}

std::optional<int> unitIndexByRosterId(const BattleState& state, const Roster& roster, int rosterId) {
    for (size_t i = 0; i < state.units.size(); ++i) {
        const UnitRecord* r = unitRecordOf(state.units[i], roster);
        if (r && r->id == rosterId) return int(i);
    }
    return std::nullopt;
}

int unitTypeIdOf(const BattleUnit& unit, const Roster& roster) {
    const UnitRecord* rec = unitRecordOf(unit, roster);
    return rec ? rec->unitTypeId : -1;
}

int unitFullMp(const BattleUnit& unit, const SpreadTable& unitTypes) {
    return cellIntAt(unitTypes, unit.unitTypeIdx, findColumn(unitTypes, "MP"), unit.mp);
}

const std::vector<int>& BattleState::unitsAt(int hexId) const {
    static const std::vector<int> kEmpty;
    const auto it = unitsByHex_.find(hexId);
    return it == unitsByHex_.end() ? kEmpty : it->second;
}

std::array<int, 2> BattleState::vpPairAt(const ScenarioMap& map, int hexId) const {
    return vpPairAt(hexAt(map, hexId), hexId);
}

std::array<int, 2> BattleState::vpPairAt(const MapHex* hex, int hexId) const {
    if (const auto it = vpPairs.find(hexId); it != vpPairs.end()) return it->second;
    return hex ? std::array<int, 2>{vpValueOf(*hex, 0), vpValueOf(*hex, 1)} : std::array<int, 2>{};
}

int BattleState::vpValueAt(const ScenarioMap& map, int hexId, int side) const {
    return side == 0 || side == 1 ? vpPairAt(map, hexId)[size_t(side)] : 0;
}

int BattleState::meleeVpCountAt(const ScenarioMap& map, int hexId) const {
    if (const auto it = meleeVpCounts.find(hexId); it != meleeVpCounts.end()) return it->second;
    const MapHex* hex = hexAt(map, hexId);
    return hex ? hex->meleeVpCount : 0;
}

std::optional<int> BattleState::stateIndexForRoster(int rosterIndex) const {
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].rosterIndex == rosterIndex) return int(i);
    return std::nullopt;
}

int BattleState::nextRosterRecordAfter(int rosterIndex) const {
    if (rosterIndex < 0) return -1;
    int next = rosterIndex + 1;
    for (;;) {
        const std::optional<int> idx = stateIndexForRoster(next);
        if (!idx || !removedFromRoster(units[size_t(*idx)])) return next;
        ++next;
    }
}

bool BattleState::pendingRemovalThisAttack(const BattleUnit& u) const {
    for (const int idx : removalsPendingThisAttack)
        if (&units[size_t(idx)] == &u) return true;
    return false;
}

bool BattleState::removedFromRoster(const BattleUnit& u) const {
    return (u.outcomeCode == kOutcomeRemoved && !pendingRemovalThisAttack(u)) || u.outcomeCode == kOutcomeExited;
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

void BattleState::stepUnit(int unitIdx, int toHexId, const SpreadTable& unitTypes) {
    if (units[size_t(unitIdx)].hexId == toHexId) return;
    moveUnit(unitIdx, toHexId);
    const auto it = unitsByHex_.find(toHexId);
    if (it == unitsByHex_.end() || it->second.size() < 2 || it->second.back() != unitIdx) return;
    if (unitClassOf(units[size_t(unitIdx)], unitTypes) == 2) std::swap(it->second.front(), it->second.back());
}

void BattleState::placeUnitInRosterOrder(int unitIdx, int toHexId) {
    moveUnit(unitIdx, toHexId);
    if (occupiesBoard(units[size_t(unitIdx)])) vpOwner[toHexId] = units[size_t(unitIdx)].side;  // 412b1d
    const auto it = unitsByHex_.find(toHexId);
    if (it != unitsByHex_.end()) sortStackByRoster(it->second);
}

void BattleState::sortStackByRoster(std::vector<int>& stack) const {
    // Reinforcements join units at the end, regardless of their roster slot.
    if (stack.size() < 2) return;
    std::sort(stack.begin(), stack.end(),
              [this](int a, int b) { return units[size_t(a)].rosterIndex < units[size_t(b)].rosterIndex; });
}

void BattleState::sortStacksByRoster() {
    for (auto& [hex, stack] : unitsByHex_) sortStackByRoster(stack);
}

void BattleState::evictUnit(int unitIdx) {
    const BattleUnit& unit = units[size_t(unitIdx)];
    const auto it = unitsByHex_.find(unit.hexId);
    if (it == unitsByHex_.end()) return;
    std::vector<int>& list = it->second;
    list.erase(std::remove(list.begin(), list.end(), unitIdx), list.end());
    if (list.empty()) unitsByHex_.erase(it);
}

void BattleState::deleteFromRoster(int unitIdx) {
    evictUnit(unitIdx);
    BattleUnit& unit = units[size_t(unitIdx)];
    unit.outcomeCode = kOutcomeExited;
    unit.menAtRemoval = unit.men;
    unit.men = 0;
    sortStacksByRoster();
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
    st.scenarioLevel = set.info.level;
    st.vpRules = set.vpRules;
    // .SCF VP=a,b (00471f80 472241 -> [0x4ec1a4]) is copied into [0x7d0fb0] at load (405512..405522); the
    // two stay equal all battle. A missing field leaves 0.
    st.origVp = st.vpAccrued = st.vpHexValue = set.info.initialVp();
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
        s.id = l.id;
        s.health = l.health;
        s.side = l.side;
        s.u6 = l.u6;
        s.u7 = l.u7;
        s.u8 = l.u8;
        s.branchId = l.branchId;
        s.rankId = l.rankId;
        s.rankIdx = set.ranks.indexOfId(l.rankId);
        s.outOfAction = l.outOfAction;
        s.minted = l.minted;
        s.woundedThisBattle = l.woundedThisBattle;
        s.homeOrgId = l.commandId;  // .LDR f12 -> +0x84; deriveHomeOrgIds below overwrites named leaders
        // A carried mint's name is the one 00462f90 built, kept in its army record; a file
        // leader's name stays its record's (LeaderRecord::name), so s.name stays empty for it.
        // The uniqueness check (0041d5a0) sees mints and names edited during this battle.
        if (l.minted) {
            s.name = l.name;
            s.portraitGfxId = l.portraitGfxId;
        }
    }
    st.orgs = makeOrgStates(set);
    deriveHomeOrgIds(st);  // the load-time resolve 00408b70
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
    seedOwnersFromMap(st, set.map);
    stampOccupantOwners(st, set.map);
    return st;
}

void deriveHomeOrgIds(BattleState& state) {
    // Leader id -> the id of the last org naming it. The org pass joins by id, so every row with
    // a named id takes the org's id (pins-writeback §6).
    std::unordered_map<int, int> lastNamingOrgId;
    const auto name = [&](int leaderIdx, int orgId) {
        if (leaderIdx >= 0 && size_t(leaderIdx) < state.leaders.size())
            lastNamingOrgId[state.leaders[size_t(leaderIdx)].id] = orgId;
    };
    for (const OrgState& org : state.orgs) {
        name(org.commanderIdx, org.id);  // 408d3e
        name(org.u18LeaderIdx, org.id);  // 408d60
        for (const int idx : org.poolIdx) name(idx, org.id);  // 408d93
    }
    for (LeaderState& l : state.leaders)
        if (const auto it = lastNamingOrgId.find(l.id); it != lastNamingOrgId.end()) l.homeOrgId = it->second;
}

void seedOwnersFromMap(BattleState& state, const ScenarioMap& map) {
    for (const MapHex& hex : map.hexes)
        if (hex.u7 == 0 || hex.u7 == 1) state.vpOwner[hex.hexId] = hex.u7;
}

void stampOccupantOwners(BattleState& state, const ScenarioMap& map) {
    for (const BattleUnit& unit : state.units)
        if (BattleState::occupiesBoard(unit) && hexAt(map, unit.hexId)) state.vpOwner[unit.hexId] = unit.side;
}

void awardVp(BattleState& state, int side, int n) {
    state.vpAccrued[size_t(side)] += n;
    state.vpHexValue[size_t(side)] += n;
}

}  // namespace cwg2
