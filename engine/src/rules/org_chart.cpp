#include "rules/org_chart.h"

#include "rules/movement.h"  // hexDistance (00434080)

namespace cwg2 {

std::optional<int> firstOrgWithId(const BattleState& s, int id) {
    for (size_t o = 0; o < s.orgs.size(); ++o)
        if (s.orgs[o].id == id) return int(o);
    return std::nullopt;
}

namespace {

// 0044acf0 and 0044ade0 differ only in the ancestor slot. 00408b70 leaves
// missing ancestor indices zero and resolves duplicate ids by the last match.
const BattleUnit* partnerFor(const BattleState& s, const BattleUnit& unit, size_t slot) {
    if (!validOrg(s, unit.orgIdx)) return nullptr;
    const int id = s.orgs[size_t(unit.orgIdx)].ancestorIds[slot];
    int ancestor = 0;
    for (size_t o = s.orgs.size(); o-- > 0;)
        if (s.orgs[o].id == id) {
            ancestor = int(o);
            break;
        }
    if (ancestor == unit.orgIdx) return nullptr;
    const BattleUnit* partner = nullptr;
    for (const BattleUnit& u : s.rosterRecords())
        if ((u.orgIdx == ancestor || u.attachedOrgIdx == ancestor) && !s.removedFromRoster(u) &&
            (!partner || u.rosterIndex > partner->rosterIndex))
            partner = &u;
    return partner;
}

}  // namespace

const BattleUnit* commandingHqUnit(const BattleState& s, const BattleUnit& unit) {
    return partnerFor(s, unit, s.scenarioLevel == 2 ? 0 : 1);
}

const BattleUnit* commandingOfficerUnit(const BattleState& s, const BattleUnit& unit) {
    return partnerFor(s, unit, s.scenarioLevel == 2 ? 1 : 2);
}

// 0044abe0. The half-start snapshot covers both armies and pending arrivals.
void refreshCommanderBands(BattleState& s) {
    if (!s.blendCommanders) return;
    for (BattleUnit& u : s.rosterRecords()) {
        const auto distance = [&](const BattleUnit* other) {
            return other ? hexDistance(s.recordHexId(u), s.recordHexId(*other)) : kNoneId;
        };
        const int d = distance(commandingHqUnit(s, u));
        u.hqBand = d <= 3 ? 1 : d <= 8 ? 2 : 0;
        u.commanderNear = distance(commandingOfficerUnit(s, u)) <= 3;
    }
}

std::optional<int> reassignableCommander(const BattleState& s, int source, const SpreadTable& unitTypes) {
    if (source < 0 || size_t(source) >= s.units.size()) return std::nullopt;
    const BattleUnit& u = s.units[size_t(source)];
    if (!BattleState::occupiesBoard(u) || u.side != s.currentSide || !validOrg(s, u.attachedOrgIdx) ||
        u.mp != unitFullMp(u, unitTypes))
        return std::nullopt;
    const int leader = s.orgs[size_t(u.attachedOrgIdx)].commanderIdx;
    return validLeader(s, leader) ? std::optional<int>(leader) : std::nullopt;
}

bool inCommanderGroup(const BattleState& s, const BattleUnit& u, int attachedOrg) {
    if (!validOrg(s, attachedOrg) || !validOrg(s, u.orgIdx)) return false;
    const OrgState& org = s.orgs[size_t(attachedOrg)];
    // 004dcdb0: division in a brigade-scale scenario, brigade at regiment scale.
    if ((s.scenarioLevel != 2 && s.scenarioLevel != 3) || org.level != s.scenarioLevel - 1) return false;
    const size_t slot = size_t(org.level);
    return s.orgs[size_t(u.orgIdx)].ancestorIds[slot] == org.ancestorIds[slot];
}

std::optional<int> reassignCommander(BattleState& s, int source, int hexId, const SpreadTable& unitTypes,
                                     int placementGate) {
    if (!reassignableCommander(s, source, unitTypes)) return std::nullopt;
    const auto& occupants = s.unitsAt(hexId);
    if (occupants.empty()) return std::nullopt;
    BattleUnit& from = s.units[size_t(source)];
    BattleUnit& to = s.units[size_t(occupants.front())];
    const int org = from.attachedOrgIdx;
    if (to.side != from.side || !inCommanderGroup(s, to, org) ||
        s.orgs[size_t(to.orgIdx)].level <= s.orgs[size_t(org)].level || to.arrivalTurn != placementGate)
        return std::nullopt;
    // The order is significant for a click on the current carrier. All partner
    // lookups read these live indices, so no cached backreferences need repair.
    from.attachedOrgIdx = -1;
    to.attachedOrgIdx = org;
    return occupants.front();
}

// 466bf6..466c58 (+15) and 466f3c..466f96 / 4670ec..467146 (settle x3.0): 00434080 <= 3, then the
// partner's +0xb0 == 1. A pending partner is measured from its stored hex and formation. A
// partner trapped earlier in the same attack is measured from hex -1 (004974c0 at 498e0b; #91):
// 00434080 does not special-case it, so it is (col 0, row -1), within 3 only near the corner.
bool commandingHqNearInLine(const BattleState& s, const BattleUnit& unit) {
    const BattleUnit* partner = commandingHqUnit(s, unit);
    return partner && hexDistance(s.recordHexId(*partner), s.recordHexId(unit)) <= 3 &&
           partner->formation == 1;
}

}  // namespace cwg2
