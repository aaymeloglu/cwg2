#pragma once

// Grounded combat-invariant / modal-completeness helpers, shared between the
// synthetic Tier-1 harness (combat_harness_test.cpp) and the real-BULL1 Tier-2
// script (corpus_battle_test.cpp's reshaped determinism/invariant pair). These
// helpers encode the owner's GOVERNING RULE: every assertion is either a
// LOGICAL INVARIANT any correct combat must satisfy ([INV]) or a FACT KNOWN
// FROM DECOMPILING THE ORIGINAL, cited in-code ([RE <file>:<line>]). There are
// NO assertions on recorded/replayed magnitudes here -- a resolved attack is
// checked against what MUST be true of it, never against a number a prior run
// happened to print.
//
// The two load-bearing bug-class catches this file exists for:
//   * the always-rout regression (a fresh healthy defender routed on first
//     contact) -- caught structurally by the callers' B2 setups, and the
//     eliminated/retreat bookkeeping here backs them via A1 conservation;
//   * the +9900 modal (the raw 0x26ac firepower TOTAL leaking into the modal's
//     Firepower cell) -- caught by A2b (each Firepower cell within its slot-sum
//     bound) and A4 (no "9900" reaches the modal string).

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/stat_roller.h"
#include "shell/screens/battle_screen.h"

namespace cwg2::harness {

// The largest per-slot term of the report's Firepower row: round(9999 x 0.05) (reportFirepowerSums).
constexpr int kFirepowerSlotTermMax = 500;

// Elementwise >= for the per-side loss accumulators (the monotonicity test,
// used by both invariant sweeps).
inline bool ge2(const std::array<int, 2>& x, const std::array<int, 2>& y) { return x[0] >= y[0] && x[1] >= y[1]; }

// ---------------------------------------------------------------------------
// A4 modal completeness -- drive formatAttackResultModal DIRECTLY and prove the
// +9900 / single-column class can't recur: both column headers present, all
// four rows present, every numeric cell parses and matches its AttackResult
// source, Firepower magnitudes within the A2b bound, and no "9900" sentinel reaches the string.
// ---------------------------------------------------------------------------

// Pull every signed integer token out of one modal line. Labels ("Firepower",
// "Casualties", "Morale/VPs", "Supply") carry no digits, so the only tokens are
// the two right-justified column cells.
inline std::vector<int> parseSignedInts(const std::string& s) {
    std::vector<int> out;
    size_t i = 0;
    while (i < s.size()) {
        const bool digit = std::isdigit(static_cast<unsigned char>(s[i]));
        const bool signedDigit = (s[i] == '+' || s[i] == '-') && i + 1 < s.size() &&
                                 std::isdigit(static_cast<unsigned char>(s[i + 1]));
        if (digit || signedDigit) {
            size_t j = (s[i] == '+' || s[i] == '-') ? i + 1 : i;
            while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
            out.push_back(std::atoi(s.substr(i, j - i).c_str()));  // atoi handles a leading '+'
            i = j;
        } else {
            ++i;
        }
    }
    return out;
}

inline std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> lines;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == '\n') {
            lines.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return lines;
}

inline void assertModalWellFormed(const AttackResult& result) {
    const std::string modal = BattleScreen::formatAttackResultModal(result);
    INFO("modal:\n" << modal);

    // Both columns exist (single-column mutation drops one of these).
    CHECK(modal.find("Attacker") != std::string::npos);  // [RE gameplay.md:79-85] two-column Attacker|Defender modal
    CHECK(modal.find("Defender") != std::string::npos);  // [RE gameplay.md:79-85]
    // The saturated 0x26ac (=9900) firepower TOTAL must never reach the string.
    CHECK(modal.find("9900") == std::string::npos);  // [RE attackFirePowerTotal] the +9900 bug printed this clamp

    const std::vector<std::string> lines = splitLines(modal);
    auto rowInts = [&](const std::string& label) -> std::vector<int> {
        for (const auto& ln : lines)
            if (ln.rfind(label, 0) == 0) return parseSignedInts(ln);
        return {};
    };

    const std::vector<int> fp = rowInts("Firepower");
    REQUIRE(fp.size() == 2);  // [RE gameplay.md:79-85] Firepower row carries BOTH side cells (single-column drops one)
    CHECK(fp[0] == result.attackerFirePowerDelta);  // [INV] cell mirrors its AttackResult source
    CHECK(fp[1] == result.defenderFirePowerDelta);  // [INV]
    CHECK(std::abs(fp[0]) <= kFirepowerSlotTermMax);  // the A2b bound below
    CHECK(std::abs(fp[1]) <= 2 * kFirepowerSlotTermMax);

    const std::vector<int> cas = rowInts("Casualties");
    REQUIRE(cas.size() == 2);  // [RE gameplay.md:79-85]
    CHECK(cas[0] == result.attackerCasualties);  // [INV] cell mirrors source
    CHECK(cas[1] == result.defenderCasualties);  // [INV]
    CHECK(cas[0] >= 0);  // [INV] a casualty count is never negative
    CHECK(cas[1] >= 0);  // [INV]

    const std::vector<int> morale = rowInts("Morale/VPs");
    REQUIRE(morale.size() == 2);                          // [RE gameplay.md:79-85]
    CHECK(morale[0] == result.attackerMoraleChange);       // [INV] cell mirrors its own per-side AttackResult source
    CHECK(morale[1] == result.defenderMoraleChange);       // [INV]

    const std::vector<int> supply = rowInts("Supply");
    REQUIRE(supply.size() == 2);            // [RE gameplay.md:79-85]
    // The Attacker cell is 0048fb20's [0x6026cc] (48fec5), the Defender cell [0x6026d0] (49004b): the supply
    // captured this attack. Their sign and roles are checked on the producer, in assertAttackInvariants' A2c.
    CHECK(supply[0] == result.supplyCaptured[0]);  // [INV] cell mirrors its own per-side AttackResult source
    CHECK(supply[1] == result.supplyCaptured[1]);  // [INV]
}

// ---------------------------------------------------------------------------
// The full A-sweep: run after EVERY resolved (or rejected) attack. `before` is a
// value copy of the BattleState taken immediately before resolveAttack; `after`
// is the same state after it. Every assertion is [INV] or [RE ...]-tagged.
// ---------------------------------------------------------------------------
inline void assertAttackInvariants(const BattleState& before, const BattleState& after, const AttackResult& result,
                                   int attackerIdx, int targetHexId) {
    // [INV] resolveAttack never adds or erases units (a destroyed unit keeps men==0 in
    // place, a retreat only moves), so the two vectors stay index-aligned.
    REQUIRE(before.units.size() == after.units.size());

    CHECK(after.hasValidUnitIndex());

    // ---- A3 illegal path: a rejected attack leaves state byte-for-byte equal ----
    if (!result.ok) {
        // legality (the attack ladder, resolveAttack's preflight) is checked BEFORE any mutation.
        CHECK(before == after);
        return;  // the remaining sweep presumes a resolved attack
    }

    // The attacker slots: A0, then A1 (#11 ruling B), with each slot's last 00498990 entry.
    std::vector<int> attackerSlots{attackerIdx};
    if (result.secondAttackerIdx >= 0) attackerSlots.push_back(result.secondAttackerIdx);
    const auto slotEntry = [&](int unitIdx) -> const AttackResult::AttackerBreak* {
        const auto& breaks = result.attackerBreaks;
        const auto it = std::find_if(breaks.rbegin(), breaks.rend(), [&](const auto& b) { return b.unitIdx == unitIdx; });
        return it == breaks.rend() ? nullptr : &*it;
    };

    // ---- A1a bounds + A1b monotonic men ----
    long totalMenLost = 0;
    for (size_t i = 0; i < after.units.size(); ++i) {
        const BattleUnit& b = before.units[i];
        const BattleUnit& a = after.units[i];
        CHECK(a.men >= 0);          // [INV] strength is never negative
        CHECK(a.men <= a.origMen);  // [INV] strength never exceeds the starting TOE
        CHECK(a.men <= b.men);      // [INV] an attack only removes men, never adds them
        totalMenLost += (b.men - a.men);
    }

    // ---- A1c losses accumulators are monotonic non-decreasing ----
    CHECK(ge2(after.losses.killed, before.losses.killed));                  // [INV] cumulative totals only grow
    CHECK(ge2(after.losses.wounded, before.losses.wounded));                // [INV]
    CHECK(ge2(after.losses.surrendered, before.losses.surrendered));          // [INV]
    CHECK(ge2(after.losses.deserted, before.losses.deserted));              // [INV]
    CHECK(ge2(after.losses.leadersKilled, before.losses.leadersKilled));    // [INV]
    CHECK(ge2(after.losses.leadersWounded, before.losses.leadersWounded));  // [INV]

    // ---- A1 conservation: every man removed is fully accounted for ----
    // A removed unit's residual strength lands in losses.surrendered (Men Surrendered) or losses.deserted
    // (Men Deserted): 00498be0's trapped branch picks by adjacency (498d4b / 498dbd).
    const long elimDelta = long(after.losses.surrendered[0] - before.losses.surrendered[0]) +
                           (after.losses.surrendered[1] - before.losses.surrendered[1]) +
                           (after.losses.deserted[0] - before.losses.deserted[0]) +
                           (after.losses.deserted[1] - before.losses.deserted[1]);
    // [INV] men lost == casualty ROLE totals (applyCasualtySeverity decrements, which feed
    // defender/attackerCasualties one-for-one) + a destroyed unit's residual strength (above).
    // Dropping any casualty breaks this equality.
    // The totals also hold 0048f7a0's trapped-strength add (#93), which removes no men; take it out.
    const long shotLosses = long(result.defenderCasualties - result.defenderTrappedStrength) +
                            (result.attackerCasualties - result.attackerTrappedStrength);
    // 00497760's early delete (4977c9..497855) takes a unit off with the men it held and tallies none (#224):
    // those men are the only other loss, at least 1 and at most its men before, per early-deleted unit.
    long earlyDeletedMenBefore = 0;
    int earlyDeletes = 0;
    for (const RoutFlight& f : result.routFlights) {
        if (f.exit != RoutExit::kEarlyDelete) continue;
        earlyDeletedMenBefore += before.units[size_t(f.unitIdx)].men;
        ++earlyDeletes;
    }
    const long untallied = totalMenLost - (shotLosses + elimDelta);
    CHECK(untallied >= earlyDeletes);
    CHECK(untallied <= earlyDeletedMenBefore);

    // ---- A1d killed/wounded rounding bound ----
    const long kwDelta = long(after.losses.killed[0] - before.losses.killed[0]) +
                         (after.losses.killed[1] - before.losses.killed[1]) +
                         (after.losses.wounded[0] - before.losses.wounded[0]) +
                         (after.losses.wounded[1] - before.losses.wounded[1]);
    const long casualtyRole = shotLosses;
    // Per-defender hits, plus the return fire: one round, or with A1 one hit on each slot per gun (48ee89..48f0bd).
    const int defenderSlots = int(before.unitsAt(targetHexId).size());
    const int maxHits = defenderSlots + (result.secondAttackerIdx >= 0 ? 2 * defenderSlots : 1);
    // [RE applyCasualtySeverity] killed and wounded are INDEPENDENT round(menKilled*1/3) / round(menKilled*2/3)
    // splits, so their sum drifts from the men-lost role total by at most 1 per casualty application. Never
    // asserted EQUAL (that laundered rounding bugs); bounded instead.
    CHECK(std::labs(kwDelta - casualtyRole) <= maxHits);

    // ---- A2a casualty magnitude bounds ----
    long targetMenBefore = 0;
    for (int idx : before.unitsAt(targetHexId)) targetMenBefore += before.units[size_t(idx)].men;
    CHECK(result.defenderCasualties <= targetMenBefore);  // [INV] can't kill more defenders than were in the hex
    if (attackerIdx >= 0 && size_t(attackerIdx) < before.units.size()) {
        long attackerMenBefore = 0;
        for (int idx : attackerSlots) attackerMenBefore += before.units[size_t(idx)].men;
        CHECK(result.attackerCasualties <= attackerMenBefore);  // [INV] return fire <= the attacker slots' strength
    }

    // ---- A2b THE ANTI-+9900 BOUND ----
    // Each Firepower cell is a difference of slot sums of round(00465a20 x k) (#97): 00465a20 caps at
    // 9999 and k is at most 0.05, so a slot term is at most 500; one or two attacker slots (A1: 48f914), two
    // defender slots. The +9900 bug leaked attackFirePowerTotal's clamped 0x26ac internal TOTAL here instead.
    CHECK(std::abs(result.attackerFirePowerDelta) <= int(attackerSlots.size()) * kFirepowerSlotTermMax);
    CHECK(std::abs(result.defenderFirePowerDelta) <= 2 * kFirepowerSlotTermMax);

    // ---- A2c supply ----
    for (const BattleUnit& u : after.units) CHECK(u.supply >= 0);         // [INV] a supply counter never goes negative
    // [RE 0048e740 48ed75..48ed95] flat per-attack ammo cost
    CHECK(result.supplyCost >= 0);
    CHECK(result.supplyCost <= (result.exchanges == 2 ? 2 : 1));  // a melee exchange 2 charges a second point
    // [RE 00498990 498b6a, 00498be0 498edb] supply conservation: the attacker (A0) pays the
    // flat cost; then each attacker slot 00498990 broke (its attackerBreaks entry) loses, on a withdrawal,
    // min(2, what is left), even on its own hex; in melee every defender slot
    // pays 1 when it has any (48afd9 / 48cc57, Stage 16 T5); a defender that retreated then
    // loses 00498be0's found-branch 2 (> 2 loses 2, else 0). A routed unit's 00497760 (497dad) then
    // takes the rest: a routed attacker slot (0048dee0's seeded-2 attacker included), and a moved defender now
    // routed (a defender already routed before the attack may have withdrawn on a slot 1 instead). 00497760's
    // early delete (a unit at its flee target, outcome 5, DEVIATION #224) takes none: the unit leaves with what
    // it had.
    const bool melee = isMeleeDispatch(result.dispatch);
    const std::vector<int>& targetOccupants =
        result.defenderHexIdAtStart >= 0 ? before.unitsAt(result.defenderHexIdAtStart) : std::vector<int>{};
    const auto meleeDefender = [&](int idx) {
        if (!melee) return false;
        if (int(targetOccupants.size()) == result.defenderCount)
            return std::find(targetOccupants.begin(), targetOccupants.end(), idx) != targetOccupants.end();
        return idx == result.defenderIdx;  // the Specialist collapse keeps one slot
    };
    int defenderSupplyPaid = 0;
    for (size_t i = 0; i < after.units.size(); ++i) {
        const int b = before.units[i].supply;
        int expected = b;
        if (std::find(attackerSlots.begin(), attackerSlots.end(), int(i)) != attackerSlots.end()) {
            if (int(i) == attackerIdx) expected -= result.supplyCost;
            const AttackResult::AttackerBreak* entry = slotEntry(int(i));
            if (entry && entry->kind == CombatOutcomeKind::kRetreat) expected -= std::min(2, expected);
            if (entry && entry->kind == CombatOutcomeKind::kRout && after.units[i].outcomeCode != kOutcomeRemoved)
                expected = 0;
        } else {
            // [RE 0048e740 48f110..48f11e] each counterfiring gun pays one supply when it has any.
            for (const auto& shot : result.counterBatteryShots)
                if (shot.gunIdx == int(i) && expected > 0) --expected;
            if (meleeDefender(int(i))) {
                // Artillery can swap the slots. The primary is always slot 0.
                const size_t slot = int(i) == result.defenderIdx ? 0 : 1;
                const bool twice = result.exchanges == 2 && !result.defenderOutAfterFirst[slot];  // 48bb7e / 48d881
                const int paid = std::min(expected, twice ? 2 : 1);
                expected -= paid;
                defenderSupplyPaid += paid;
            }
            // A removed unit keeps its last hex: a trapped one its own, an early-deleted one (#224) the hex
            // 00498be0 moved it to.
            if (after.units[i].hexId != before.units[i].hexId) {
                expected = expected > 2 ? expected - 2 : 0;
                // For a defender routed before the attack, either value passes (the slot is not in the result).
                if (after.units[i].outcomeCode == kOutcomeRouted &&
                    (before.units[i].outcomeCode != kOutcomeRouted || after.units[i].supply == 0))
                    expected = 0;
            }
        }
        CHECK(after.units[i].supply == expected);
    }
    // [RE 00494750 4947a8 / 4947af / 4947c5..4947cd] every supply captured in an attack lands in Supply
    // Captured and the capturer's pool, and in one of the attack's two report cells.
    const auto sum2 = [](const std::array<int, 2>& a) { return long(a[0]) + a[1]; };
    const long capturedDelta = sum2(after.losses.supplyCaptured) - sum2(before.losses.supplyCaptured);
    CHECK(capturedDelta == sum2(result.supplyCaptured));
    for (size_t side = 0; side < 2; ++side)
        CHECK(after.supplyPool[side] - before.supplyPool[side] ==
              after.losses.supplyCaptured[side] - before.losses.supplyCaptured[side]);
    CHECK(result.supplyCaptured[0] >= 0);
    CHECK(result.supplyCaptured[1] >= 0);
    // The column is the victim's role: counter 0 at the defender sites, 1 at the attacker's (pins-supply §3.2).
    if (result.supplyCaptured[0] > 0) CHECK((result.defenderRetreated || result.defenderDestroyed));
    if (result.supplyCaptured[1] > 0)
        CHECK(std::any_of(result.attackerBreaks.begin(), result.attackerBreaks.end(), [](const auto& b) {
            return b.kind == CombatOutcomeKind::kRetreat || b.kind == CombatOutcomeKind::kRout;
        }));
    CHECK(result.defenderSupplyCost == defenderSupplyPaid);

    // ---- A2c' stat7 / stat8 writers ----
    // [Stage 16 T2 DEC record] every stat7/stat8 change of an attack is a recorded decrement call, except
    // 00463df0's stat7 <- 1 store, which immediately precedes its kind-6 health roll (T6).
    {
        BattleState replay = before;
        for (const DecrementRecord& d : result.decrementLog) {
            BattleUnit& u = replay.units[size_t(d.unitIdx)];
            if (d.source == DecrementSource::kRoutHealth) u.stat7 = 1;
            (d.stat == 8 ? u.stat8 : u.stat7) = d.after;
        }
        for (size_t i = 0; i < after.units.size(); ++i) {
            CHECK(after.units[i].stat7 == replay.units[i].stat7);
            CHECK(after.units[i].stat8 == replay.units[i].stat8);
        }
    }

    // ---- A2e no unit leaves an attack lifted (Stage 16 T6: kLiftedHexId never outlives resolveAttack) ----
    for (const BattleUnit& u : after.units) CHECK(u.hexId != kLiftedHexId);

    // ---- A2d leader health band ----
    for (const LeaderState& l : after.leaders) {
        CHECK(l.health >= 0);    // [RE 00462b80 462c7c] health is floored at 0
        // [RE combat.md Q10] .LDR f10 never exceeds 99 and the mint writes 99; health only drops
        CHECK(l.health <= 99);
    }

    // ---- A3 completeness (resolved path) ----
    CHECK(result.reason.empty());                          // [RE resolveAttack] ok == true => empty reason
    CHECK(result.defenderCasualties >= 0);                 // [INV]
    CHECK(result.attackerCasualties >= 0);                 // [INV]
    // [RE 0048e740 48ed75..48ed95] a resolved attack always spends 1
    CHECK(result.supplyCost == 1);
    CHECK(result.leadersReplaced <= result.leadersCasualty);  // [INV] a replacement can't outnumber the rolls that landed
    // [RE combat.cpp -- comboMoraleAndVp] a steady attack (neither side
    // routed, retreated, or was destroyed) contributes NOTHING to either
    // side's OUTCOME-CLASS term -- both the `low` and `high` weight tables
    // map kNone to 0.0, so that half holds regardless of either unit's
    // strength. NOT a zero-sum pair in general (combat.h's own
    // comboMoraleAndVp citation has the corrected cross-term derivation --
    // an earlier pass here wrongly asserted `attackerMoraleChange ==
    // -defenderMoraleChange` always, caught before merge by a fuller
    // raw-disasm cross-check).
    // EXCLUDES kMelee/kRearAttack (combat.h's own predictBreakOutcome
    // citation, fix round 2): those two dispatches feed an
    // AGGREGATE-ONLY escalate-only predictor result into the attacker's
    // own comboMoraleAndVp input, which can be nonzero even when the
    // persisted `attackerOutcomeKind` correctly stays kNone (the predictor
    // never touches that field) -- so "both real outcomes kNone" no
    // longer implies "both deltas zero" for those two dispatches
    // specifically; it still does for kShortNoReturn/kRangedMutual, which
    // the predictor never runs for (confirmed absent by grep over the
    // whole decompiled corpus).
    // ALSO REQUIRES zero real casualties on both sides (Stage 8 W2-A): the
    // casualty-ratio half (combat.h's own comboMoraleAndVp citation, the
    // corrected pin superseding W1-B's "confirmed dead" verdict) is additive
    // to the outcome-class term and depends on `result.attackerCasualties`/
    // `defenderCasualties`, NOT on the outcome kind -- a "steady" kNone/kNone
    // attack that still inflicted real casualties this round (e.g. a
    // kShortNoReturn hit that didn't push the defender into rout/retreat)
    // now carries a genuinely nonzero ratio-half swing even though the
    // outcome-class half alone stays 0. Zero casualties on both sides is
    // exactly the condition under which the ratio half's own per-unit
    // `thisAttackCas` terms are all 0 too.
    if (result.attackerOutcomeKind == CombatOutcomeKind::kNone &&
        result.secondAttackerOutcomeKind == CombatOutcomeKind::kNone &&
        result.defenderOutcomeKind == CombatOutcomeKind::kNone &&
        result.dispatch != CombatDispatch::kMelee && result.dispatch != CombatDispatch::kRearAttack &&
        result.attackerCasualties == 0 && result.defenderCasualties == 0) {
        CHECK(result.attackerMoraleChange == 0);
        CHECK(result.defenderMoraleChange == 0);
    }

    // ---- A6 presentation fields (Stage 7 Task 9) ----
    // [INV] the echoed indices/hex snapshots match what the caller passed in
    // and what `before` (the state immediately pre-attack) actually held --
    // a blanked/stale field here can't survive this check.
    CHECK(result.attackerIdx == attackerIdx);
    const std::vector<int>& beforeDefenders = before.unitsAt(targetHexId);
    if (!beforeDefenders.empty()) {
        CHECK(result.defenderIdx == beforeDefenders[0]);
        CHECK(result.defenderHexIdAtStart == before.units[size_t(beforeDefenders[0])].hexId);
    }
    if (attackerIdx >= 0 && size_t(attackerIdx) < before.units.size())
        CHECK(result.attackerHexIdAtStart == before.units[size_t(attackerIdx)].hexId);
    // [INV] dispatch->rearAttack: kRearAttack is ONLY ever assigned when
    // rearAttack is true (combat.cpp's own dispatch-derivation block) -- the
    // converse doesn't hold (rearAttack can be true with a non-melee weapon,
    // whose dispatch is kShortNoReturn/kRangedMutual instead), so only this
    // one-way implication is asserted.
    if (result.dispatch == CombatDispatch::kRearAttack) CHECK(result.rearAttack);
    // [INV] outcome-kind -> the existing retreated/destroyed booleans, ONE-WAY
    // only: defenderOutcomeKind models the PRIMARY defender alone, while
    // defenderRetreated/defenderDestroyed OR across every occupant of a
    // multi-unit stack -- a secondary defender's own destroy/retreat can set
    // the bool true while the primary's own kind stays kNone, so only the
    // "kind implies its own bool" direction is a true invariant, not the
    // reverse.
    if (result.defenderOutcomeKind == CombatOutcomeKind::kSurrenderDestroy) CHECK(result.defenderDestroyed);
    if (result.defenderOutcomeKind == CombatOutcomeKind::kRetreat ||
        result.defenderOutcomeKind == CombatOutcomeKind::kRout)
        CHECK(result.defenderRetreated);
    // [INV] a retreat clip needs a real destination -- kRetreat always carries
    // a resolved hex (00498be0 only reports retreated==true with a legal `hex`,
    // echoed verbatim as defenderRetreatHexId).
    if (result.defenderOutcomeKind == CombatOutcomeKind::kRetreat) CHECK(result.defenderRetreatHexId >= 0);
    // [INV] a kRout/kRetreat attacker outcome comes from 0048e740's attacker slot
    // (kRangedMutual) or a melee wrapper's attacker slot (Stage 16 T7), never from
    // kShortNoReturn, and the reported hex is where 00498990 left the attacker --
    // usually its own hex. A routed attacker's 00497760 may then move it on.
    if (result.attackerOutcomeKind == CombatOutcomeKind::kRout ||
        result.attackerOutcomeKind == CombatOutcomeKind::kRetreat) {
        CHECK(result.dispatch != CombatDispatch::kShortNoReturn);
        CHECK(result.attackerRetreatHexId >= 0);
        const AttackResult::AttackerBreak* entry = slotEntry(attackerIdx);
        REQUIRE(entry);
        CHECK(entry->kind == result.attackerOutcomeKind);
        CHECK(entry->retreatHexId == result.attackerRetreatHexId);
    }
    // [INV] A1 exists only in a counterfired 0048e740 (49601e..4960b8), on A0's hex; its kind and its 00498990
    // entry agree as A0's do; a destroyed A1 has no entry.
    if (result.secondAttackerIdx >= 0) {
        CHECK(result.dispatch == CombatDispatch::kRangedMutual);
        CHECK(result.counterBatteryFired());
        CHECK(result.secondAttackerIdx != attackerIdx);
        CHECK(before.units[size_t(result.secondAttackerIdx)].hexId == result.attackerHexIdAtStart);
        const AttackResult::AttackerBreak* entry = slotEntry(result.secondAttackerIdx);
        if (result.secondAttackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy) CHECK_FALSE(entry);
        else CHECK((entry ? entry->kind : CombatOutcomeKind::kNone) == result.secondAttackerOutcomeKind);
    } else {
        CHECK(result.secondAttackerOutcomeKind == CombatOutcomeKind::kNone);
    }
    for (const AttackResult::AttackerBreak& b : result.attackerBreaks)
        CHECK(std::find(attackerSlots.begin(), attackerSlots.end(), b.unitIdx) != attackerSlots.end());
    for (const int slot : attackerSlots) {
        const BattleUnit& unit = after.units[size_t(slot)];
        // [INV] a withdrawn slot is where 00498990 left it.
        if (const AttackResult::AttackerBreak* entry = slotEntry(slot)) {
            CHECK(entry->retreatHexId >= 0);
            if (entry->kind == CombatOutcomeKind::kRetreat) CHECK(entry->retreatHexId == unit.hexId);
            // [INV] a routed slot's 00497760 starts where 00498990 left it; a flight ends on its final hex, an
            // early delete removes it.
            if (entry->kind == CombatOutcomeKind::kRout) {
                const auto flight = std::find_if(result.routFlights.begin(), result.routFlights.end(),
                                                 [&](const RoutFlight& f) { return f.unitIdx == slot; });
                REQUIRE(flight != result.routFlights.end());
                CHECK(flight->fromHexId == entry->retreatHexId);
                if (flight->exit == RoutExit::kFled) CHECK(flight->toHexId == unit.hexId);
                if (flight->exit == RoutExit::kEarlyDelete) CHECK(unit.outcomeCode == kOutcomeRemoved);
            }
        }
        // Return-fire casualties zeroed it: the port's relocation never removes an attacker slot
        // (00498990 cannot; 00497760's early delete can, and is outcome 5, #224).
        const CombatOutcomeKind kind =
            slot == attackerIdx ? result.attackerOutcomeKind : result.secondAttackerOutcomeKind;
        if (kind == CombatOutcomeKind::kSurrenderDestroy) CHECK(unit.men == 0);
    }

    // ---- A4 modal ----
    assertModalWellFormed(result);
}

// ---------------------------------------------------------------------------
// The lighter per-ORDER invariant sweep (move / dig-in / rest / formation
// toggle): the subset of the A-invariants that hold after ANY order, attack or
// not. Attacks additionally get the full assertAttackInvariants above. Not used
// across TurnController::endHalf, which may append arrived reinforcements and so
// change units.size().
// ---------------------------------------------------------------------------
inline void assertStateInvariants(const BattleState& before, const BattleState& after) {
    REQUIRE(before.units.size() == after.units.size());  // [INV] a single order never adds or drops a unit
    for (size_t i = 0; i < after.units.size(); ++i) {
        CHECK(after.units[i].men >= 0);                       // [INV] strength never negative
        CHECK(after.units[i].men <= after.units[i].origMen);  // [INV] never exceeds the starting TOE
        CHECK(after.units[i].men <= before.units[i].men);     // [INV] no order restores lost men
        CHECK(after.units[i].supply >= 0);                    // [INV] a supply counter never goes negative
    }
    CHECK(ge2(after.losses.killed, before.losses.killed));                  // [INV] cumulative totals only grow
    CHECK(ge2(after.losses.wounded, before.losses.wounded));                // [INV]
    CHECK(ge2(after.losses.surrendered, before.losses.surrendered));          // [INV]
    CHECK(ge2(after.losses.deserted, before.losses.deserted));              // [INV]
    CHECK(ge2(after.losses.leadersKilled, before.losses.leadersKilled));    // [INV]
    CHECK(ge2(after.losses.leadersWounded, before.losses.leadersWounded));  // [INV]
    for (const LeaderState& l : after.leaders) {
        CHECK(l.health >= 0);    // [RE 00462b80 462c7c]
        // [RE combat.md Q10] .LDR f10 never exceeds 99 and the mint writes 99; health only drops
        CHECK(l.health <= 99);
    }
}

}  // namespace cwg2::harness
