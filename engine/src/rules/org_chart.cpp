#include "rules/org_chart.h"

#include "rules/movement.h"  // hexDistance (00434080)

namespace cwg2 {

std::optional<int> firstOrgWithId(const BattleState& s, int id) {
    for (size_t o = 0; o < s.orgs.size(); ++o)
        if (s.orgs[o].id == id) return int(o);
    return std::nullopt;
}

// 0044acf0 (44acf0..44ad72). The partner is org +0xd0 as 00408b70 re-derives it: the last unit in
// roster order naming the org in .UDT f1 or f22. Unlike orgHasUnit it counts f22 (QUALITY-LEDGER
// S23-1). Port bound: units dropped at load are not searched.
const BattleUnit* commandingHqUnit(const BattleState& s, const BattleUnit& unit) {
    // Port guard: hand-built fixtures without orgs.
    if (unit.orgIdx < 0 || size_t(unit.orgIdx) >= s.orgs.size()) return nullptr;
    const OrgState& org = s.orgs[size_t(unit.orgIdx)];
    // 00408b70 stores the matching row for an ancestor id (+0x94 from +0x90, +0x9c from +0x98), else 0: the
    // table is zero-allocated and the store is skipped on no match. The corpus never reaches the 0 case.
    const int ancestor = firstOrgWithId(s, org.ancestorIds[s.scenarioLevel == 2 ? 0 : 1]).value_or(0);
    if (ancestor == unit.orgIdx) return nullptr;
    const BattleUnit* partner = nullptr;
    for (const auto* units : {&s.units, &s.pendingReinforcements})
        for (const BattleUnit& u : *units)
            if ((u.orgIdx == ancestor || u.attachedOrgIdx == ancestor) && !s.removedFromRoster(u) &&
                (!partner || u.rosterIndex > partner->rosterIndex))
                partner = &u;
    return partner;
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
