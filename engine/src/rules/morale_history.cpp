#include "rules/morale_history.h"

#include <algorithm>

#include "rules/combat_basics.h"
#include "rules/org_chart.h"

namespace cwg2 {

namespace {

// 00467c80 shifts both matching echelons down one rung outside level 2.
struct HistoryTerms {
    int self;
    int lower = 0;
    int upper = 0;
    int side = 0;
};

// 00467a60 compares raw ancestor IDs, including equal 99999 sentinels. 00467bb0 clamps every
// arrived member of the side, even when its own increment is zero.
void applyHistory(BattleState& state, const BattleUnit& actor, HistoryTerms terms) {
    const auto* org = validOrg(state, actor.orgIdx) ? &state.orgs[size_t(actor.orgIdx)] : nullptr;
    const int side = org ? org->side : actor.side;
    const size_t upper = state.scenarioLevel == 2 ? 0 : 1;
    for (BattleUnit& unit : state.units) {
        if (unit.side != side || unit.arrivalTurn != 0 || state.removedFromRoster(unit)) continue;
        long long delta = terms.side;
        if (&unit == &actor) delta += terms.self;
        if (org && (terms.lower || terms.upper) && validOrg(state, unit.orgIdx)) {
            const auto& ids = state.orgs[size_t(unit.orgIdx)].ancestorIds;
            if (ids[upper] == org->ancestorIds[upper]) delta += terms.upper;
            if (ids[upper + 1] == org->ancestorIds[upper + 1]) delta += terms.lower;
        }
        unit.historyStat = int(std::clamp<long long>(unit.historyStat + delta, -100, 100));
    }
}

}  // namespace

void applyOrderHistory(BattleState& state, const BattleUnit& actor, int amount) {
    applyHistory(state, actor, {amount});
}

// 44d572 runs after the executor even when the computer stops in place.
void applyMoveHistory(BattleState& state, int unitIdx, const StatRollInputs& rolls) {
    applyOrderHistory(state, state.units[size_t(unitIdx)], rolls.timeOfDayBonus == 4 ? -16 : 0);
}

void applyAdvanceHistory(BattleState& state, const BattleUnit& actor, bool objective) {
    applyHistory(state, actor, {2, 2, 2, 1});                 // 0x0c
    if (objective) applyHistory(state, actor, {2, 1, 1, 1});  // 0x13
}

void applyFriendlyFireHistory(BattleState& state, const BattleUnit& victim) {
    applyHistory(state, victim, {-20, -10, -10});  // 0x11
}

void applyHoldHistory(BattleState& state, const BattleUnit& defender) {
    applyHistory(state, defender, {1, 1});  // 0x0b
}

void applyBreakLoss(BattleState& state, const BattleUnit& unit, bool rout) {
    const int loss = rout ? -4 : -2;
    applyHistory(state, unit, {loss, loss, loss});
}

void applyBreakWin(BattleState& state, const BattleUnit& unit, bool rout) {
    const int gain = rout ? 2 : 1;
    applyHistory(state, unit, {2 * gain, gain, gain});
}

void applyRoutCheckHistory(BattleState& state, const BattleUnit& loser, const BattleUnit& winner, RoutPass pass) {
    const auto top = [&](const BattleUnit& unit) {
        return validOrg(state, unit.orgIdx) &&
               state.orgs[size_t(unit.orgIdx)].level == (state.scenarioLevel == 2 ? 0 : 1);
    };
    // Kind 4 takes the opponent's level in rear melee and on a ranged defender.
    const bool other = pass == RoutPass::kRear || pass == RoutPass::kRangedDefender;
    const auto loss = top(other ? winner : loser) ? HistoryTerms{0, 0, -10, -8} : HistoryTerms{0, -4, -3, -3};
    auto win = top(loser) ? HistoryTerms{5, 3, 3, 5} : HistoryTerms{3, 2, 2, 4};
    if (loser.side == state.currentSide) --win.side;
    const bool lossFirst = pass == RoutPass::kOrdinarySecond || pass == RoutPass::kRangedAttacker;
    if (lossFirst) applyHistory(state, loser, loss);
    if (pass != RoutPass::kRangedDefender || winner.side != loser.side) applyHistory(state, winner, win);
    if (!lossFirst) applyHistory(state, loser, loss);
}

void applyLeaderHistory(BattleState& state, const BattleUnit& victim, const BattleUnit& shooter,
                        const LeaderState& leader, bool victimIsAttacker) {
    // 00467c80 kinds -2 and -1 use the victim's echelon on both sides.
    const int first = state.scenarioLevel == 2 ? 0 : 1;
    const int level = validOrg(state, victim.orgIdx) ? state.orgs[size_t(victim.orgIdx)].level - first : -1;
    HistoryTerms loss{}, win{};
    if (level >= 0 && level < 3) {
        constexpr HistoryTerms killed[] = {{0, 0, -16, -8}, {0, -6, -6, -6}, {0, -4, -4}};
        constexpr HistoryTerms wounded[] = {{0, 0, -12, -6}, {0, -4, -4}, {0, -6}};
        constexpr HistoryTerms killCredit[] = {{8, 8, 6, 6}, {7, 7, 5, 5}, {6, 6, 8}};
        constexpr HistoryTerms woundCredit[] = {{4, 4, 3, 3}, {4, 3, 5}, {3, 7}};
        const bool survived = leader.health > 0;
        loss = survived ? wounded[level] : killed[level];
        loss.self = -roundHalfAway(leader.u8 * (survived ? 2.0 : 4.0) * 0.1);
        win = survived ? woundCredit[level] : killCredit[level];
    }
    if (victimIsAttacker) applyHistory(state, victim, loss);
    if (victimIsAttacker || victim.side != shooter.side) applyHistory(state, shooter, win);
    if (!victimIsAttacker) applyHistory(state, victim, loss);
}

}  // namespace cwg2
