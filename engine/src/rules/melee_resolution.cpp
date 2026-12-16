#include "rules/morale_history.h"
#include "rules/melee_resolution.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

#include "rules/abatis_strip.h"
#include "rules/attack_test_seam.h"
#include "rules/retreat.h"

namespace cwg2 {

namespace {

constexpr int kMeleeVpCap = 100;  // 45a82c, 45a849

}  // namespace

void addMeleeAttackVp(BattleState& state, const ScenarioMap& map, int hexId) {
    const MapHex* hex = hexAt(map, hexId);
    if (!hex || supplyFlagSum(*hex) != 0) return;  // 45a7e8..45a7f5
    const VpRules& rules = state.vpRules;
    const bool regiment = state.scenarioLevel == 3;  // [0x4ec18c] == 3 (45a80d, 45a871)
    std::array<int, 2> pair = state.vpPairAt(map, hexId);
    if (pair[0] + pair[1] > 0) {  // 45a7fb..45a80b
        const int add = regiment ? rules.attackRegiment : rules.attackBrigade;
        // Slot 0: add, cap at 100 (45a824..45a831). Slot 1: add (45a83b..45a843), then the same cap.
        // DEVIATION (#170): the original's slot-1 cap stores 100 into slot 0 and leaves slot 1 above 100
        // (45a84e); the port caps each slot at 100. re/notes/deviations.md row 12.
        for (int& v : pair) v = std::min(v + add, kMeleeVpCap);
        state.setVpPair(hexId, pair);
        return;
    }
    const int count = state.meleeVpCountAt(map, hexId) + 1;  // 45a85c..45a863
    state.setMeleeVpCount(hexId, count);
    if (count != rules.attacksToCreate) return;  // 45a869: exact match only
    const int created = regiment ? rules.creationRegiment : rules.creationBrigade;
    state.setVpPair(hexId, {created, created});  // 45a886, 45a88c
}

MeleeDispatchReason meleeDispatchReasonFor(const BattleUnit& occupant, int dir, const SpreadTable& unitTypes) {
    if (dir >= 0 && occupant.attackedFromDir[size_t(oppositeHexDirection(dir))]) return MeleeDispatchReason::kRear;
    if (occupant.formation != 0 || occupant.outcomeCode != 0) return MeleeDispatchReason::kOrdinary;
    switch (unitClassOf(occupant, unitTypes)) {
        case 1: case 2: case 7: case 8: case 9: case 10: return MeleeDispatchReason::kSurprise;
        default: return MeleeDispatchReason::kOrdinary;
    }
}

MeleeDispatchReason classifyAndMarkDefender(BattleState& state, int defenderIdx, int dir,
                                             const SpreadTable& unitTypes, bool mark) {
    const auto& defender = state.units[size_t(defenderIdx)];
    const auto reason = meleeDispatchReasonFor(defender, dir, unitTypes);
    if (mark && dir >= 0)
        for (int idx : state.unitsAt(defender.hexId)) state.units[size_t(idx)].attackedFromDir[size_t(dir)] = true;
    return reason;
}

MeleeDispatchReason classifyMeleeDispatch(BattleState& state, int attackerIdx, int targetHexId,
                                          const SpreadTable& unitTypes, const SpreadTable& weapons, bool mark) {
    const std::vector<int>& occupants = state.unitsAt(targetHexId);
    if (occupants.empty()) return MeleeDispatchReason::kOrdinary;
    const BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const auto [fromCol, fromRow] = hexColRow(attacker.hexId);
    const auto [toCol, toRow] = hexColRow(targetHexId);
    const int dir = hexDirection(toCol, toRow, fromCol, fromRow);
    if (dir < 0) return MeleeDispatchReason::kOrdinary;  // not adjacent: the direction log does not apply
    return classifyAndMarkDefender(state, occupants[0], dir, unitTypes,
                                   mark && weaponIntCol(attacker, weapons, "Range", 0) <= 1);
}

const MeleeWrapperSpec& meleeWrapperSpecFor(CombatDispatch dispatch) {
    return dispatch == CombatDispatch::kRearAttack ? kRearMeleeWrapper : kOrdinaryMeleeWrapper;
}

namespace {

// One exchange's slot arrays (CR 1 00495ea0 zeroes them at setup; V-melee "Slot layout") and the steps
// over them. Slot i is the defender in ctx.defenders[i]; the second-attacker slot A1 (0x519e3c) is not
// modelled, so its outcome cell 0x519e4c reads 0 (port bound 2).
struct MeleeExchange {
    MeleeContext& ctx;
    AttackStepInputs& in;
    BattleState& state;
    const RuleTables t;  // a view over in.tables (a struct of references)
    AttackResult& result;
    const MeleeWrapperSpec& spec;
    int att;
    size_t n;                                // 0x519e78, 1 or 2
    std::array<int, 2> defenderOutcome{};    // DO, 0x519e40 + 4i
    int attackerOutcome = 0;                 // AO, 0x519e48 (seeded from the attacker's +0xac)
    std::array<int, 2> defenderFire{};       // DF, 0x519e60 + 4i
    std::array<bool, 2> broke{};             // the out flags, 0x519e80 + 4i: written by exchange 1 only
    int exchange = 1;                        // 1, or 2 for a held Charge on a still-held hex
    std::array<double, 2> defenderSeverity{};  // each defender's fraction from the attacker's volley
    std::array<int, 2> defenderMenLost{};      // 0x519e50 + 4i: each defender's men lost to that volley

    explicit MeleeExchange(MeleeContext& c)
        : ctx(c), in(c.in), state(c.in.state), t(c.in.tables), result(c.result), spec(c.spec),
          att(c.attackerIdx), n(std::min<size_t>(c.defenders.size(), 2)) {
        attackerOutcome = state.units[size_t(att)].outcomeCode;  // CR 1 (00495ea0)
        for (size_t i = 0; i < n; ++i) defenderOutcome[i] = state.units[size_t(def(i))].outcomeCode;
    }

    int def(size_t i) const { return ctx.defenders[i]; }
    // Exchange 2 skips a defender whose out flag exchange 1 set (task-time pin B11: "unflagged only").
    bool active(size_t i) const { return exchange == 1 || !broke[i]; }
    bool alive(int idx) const { return state.units[size_t(idx)].men > 0; }

    // F (004654d0), RNG on, with the wrapper's DAT_004ee810. `scaleDown` is F's fourth argument; mode 0 is
    // the defenders' shot (Prepared-or-Natural), mode 1 the attacker's (Natural for melee).
    FirePowerContext forwardFire(bool scaleDown, FirePowerCoverMode mode) const {
        return {.formula = FirePowerFormula::kForward,
                .scaleDownFlag = scaleDown,
                .coverMode = mode,
                .coverRearState = spec.coverRearState};
    }

    // H (00465830), RNG on (arg 4 = 1 at every exchange-2 call, R6); it fixes cover mode 1.
    FirePowerContext handToHandFire(bool scaleDown) const {
        FirePowerContext fire = forwardFire(scaleDown, FirePowerCoverMode::kNaturalForMelee);
        fire.formula = FirePowerFormula::kHandToHand;
        return fire;
    }

    // The shooter's firepower context per exchange: F in exchange 1 (defenders mode 0, the attacker mode 1),
    // H in exchange 2 (48b94a / 48bbe4, 48d385 / 48d6a5).
    FirePowerContext shotFire(bool scaleDown, FirePowerCoverMode exchangeOneMode) const {
        return exchange == 1 ? forwardFire(scaleDown, exchangeOneMode) : handToHandFire(scaleDown);
    }

    // DF[i] = F(D[i], A0, 1, 1, 0, 0) / H(D[i], A0, 1, 1): every active slot draws, a defender at 0 men
    // included (R4: no skip); the scale-down flag gives an artillery defender its x0.1 and a class 1 / 2
    // one its x1/3.
    void computeDefenderFire() {
        for (size_t i = 0; i < n; ++i)
            if (active(i))
                defenderFire[i] = shotFirePower(in, def(i), att,
                                                shotFire(/*scaleDown=*/true, FirePowerCoverMode::kPreparedOrNatural));
    }

    // CR 0x1d (00467860) for every unbroken defender (48ade4 / 48c717). Skipped for a dead unit.
    void refreshUnbrokenDefenders() {
        for (size_t i = 0; i < n; ++i)
            if (!broke[i] && alive(def(i))) refreshUnitMorale(state, def(i), t);
    }

    // DO[i] = 00464330(D[i], A0, 1) (48ae09 / 48c73c; exchange 2 48b994 / 48d2fc, active slots). The log
    // keeps exchange 1's values.
    void predictDefenders() {
        for (size_t i = 0; i < n; ++i) {
            if (!active(i)) continue;
            defenderOutcome[i] = static_cast<int>(predictDefenderPreFire(state, def(i), att, t, in.rolls.difficulty,
                                                                         ctx.opts.chargeAccepted(), spec.coverRearState));
            if (exchange == 1) result.defenderPreFireOutcome[i] = defenderOutcome[i];
        }
    }

    void setBrokeFlags() {
        for (size_t i = 0; i < n; ++i) broke[i] = defenderOutcome[i] != 0;
    }

    // AO = max(AO, 00464760(A0, D0)) when some defender's pre-fire outcome is 0 (48b014..48b039 /
    // 48c78e..48c7ab); 00464760 draws nothing, so its two calls agree.
    void ratchetAttacker() {
        bool someStand = false;
        for (size_t i = 0; i < n; ++i) someStand = someStand || defenderOutcome[i] == 0;
        if (!someStand) return;
        const int predicted = static_cast<int>(predictBreakOutcome(state, att, def(0), t.unitTypes, t.weapons,
                                                                   t.terrFx, t.transFx, t.tileInfo, t.map,
                                                                   in.rolls.difficulty, spec.coverRearState));
        attackerOutcome = std::max(attackerOutcome, predicted);
    }

    // The defenders' volley (48ae31..48af5e / 48cab4..48cbe1): DF[i] scaled by its own pre-fire outcome
    // (x0.25 for 1, x1/6 for 2, each rounded by 00475250), the attacker's fraction 00462700(A0, D[i], amount,
    // slot 0x519e48 + 4i, 1, 0), its casualties with the leader roll until the first leader hit (R3), and
    // the hot-lead pair on the attacker.
    void defendersVolley() {
        int leaderArg = 0;  // esi / ebx <- 0 before the loop
        for (size_t i = 0; i < n; ++i) {
            if (!active(i)) continue;
            const int amount = scaleBySlotOutcome(defenderFire[i], defenderOutcome[i]);
            const int victimOutcome = i == 0 ? attackerOutcome : 0;  // 0x519e4c: A1, not modelled (bound 2)
            const double severity =
                attackSeverity(state, att, def(i), amount, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                               t.map, SeverityInputs{.preparedCoverEligible = false, .victimSlotOutcome = victimOutcome});
            // 00462a60's fifth argument is 0 at every melee site (task-time pin): no rear bonus.
            const CasualtyResult cas = applyShotCasualties(in, def(i), att, severity, leaderArg, /*leaderRearBonus=*/false,
                                                           &result.attackerCasualties);
            tallyLeaderCasualty(result, cas, /*victimIsAttacker=*/true);
            if (cas.leaderRolled) leaderArg = 1;  // 48af24: later shots of this volley roll no leader
            if (alive(att)) applyHotLeadStatDamage(state, att, TerrainDamageClass::kAttack, severity, in.rolls);
        }
        if (!alive(att)) result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    }

    // The attacker's volley (48b0ff..48b267 / 48c879..48c9ce): AF = F(A0, D0, scaleDown, 1, 1, 0) (one draw),
    // x0.5 when every defender broke, then x0.25 / x1/6 for the attacker's own outcome 1 / 2, each rounded;
    // two defenders split it x1.5 / x0.5 (rounded). Each defender's fraction 00462700(D[i], A0, amount,
    // DO[i], 0, 0), casualties with the leader roll always (99999), hot-lead on the defender. 0048aba0 throws
    // D1's fraction away and charges D1 with D0's (48b188 fcomp).
    void attackersVolley() {
        int af = shotFirePower(in, att, def(0), shotFire(spec.attackerScaleDownFlag,
                                                         FirePowerCoverMode::kNaturalForMelee));
        // Exchange 2: x1.25 for a class-5 attacker in formation 0, before the other factors (48bc1a / 48d3bb).
        const BattleUnit& a = state.units[size_t(att)];
        if (exchange == 2 && unitClassOf(a, t.unitTypes) == 5 && a.formation == 0) af = roundHalfAway(af * 1.25);
        // "Every defender broke": exchange 1 reads the out flags, exchange 2 the slot outcomes; a flagged
        // slot holds its non-zero exchange-1 outcome, so both are "every slot outcome is non-zero".
        bool allBroke = true;
        for (size_t i = 0; i < n; ++i) allBroke = allBroke && defenderOutcome[i] != 0;
        if (allBroke) af = roundHalfAway(af * 0.5);
        af = scaleBySlotOutcome(af, attackerOutcome);
        for (size_t i = 0; i < n; ++i) {
            if (!active(i)) continue;
            const int amount = n == 1 ? af : roundHalfAway(af * (i == 0 ? 1.5 : 0.5));
            double severity =
                attackSeverity(state, def(i), att, amount, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                               t.map, SeverityInputs{.preparedCoverEligible = true,
                                                     .victimSlotOutcome = defenderOutcome[i]});
            if (i == 1 && exchange == 1 && spec.secondDefenderReusesFirst) severity = defenderSeverity[0];
            defenderSeverity[i] = severity;
            // The 0x519e50 + 4i accumulators keep exchange 1's totals through exchange 2 (B11 pin).
            int menLost = 0;
            const CasualtyResult cas = applyShotCasualties(in, att, def(i), severity, /*leaderArg=*/99999,
                                                           /*leaderRearBonus=*/false, &menLost);
            defenderMenLost[i] += menLost;
            result.defenderCasualties += menLost;
            tallyLeaderCasualty(result, cas, /*victimIsAttacker=*/false);
            if (alive(def(i)))
                applyHotLeadStatDamage(state, def(i), TerrainDamageClass::kDefend, severity, in.rolls);
        }
    }

    void refreshAttacker() {  // CR 0x1c on A0
        if (alive(att)) refreshUnitMorale(state, att, t);
    }
    void refreshDefenders() {  // CR 0x1c on every defender
        for (size_t i = 0; i < n; ++i)
            if (alive(def(i))) refreshUnitMorale(state, def(i), t);
    }

    // Per defender: the terrain pair, kind 3 (00466870 health, then 00466730 org), supply -1, broke flag
    // (48afaf..48b001 / 48cc32..48cc7f).
    void defendersTerrainAndSupply() {
        for (size_t i = 0; i < n; ++i) {
            if (!active(i)) continue;
            if (alive(def(i)))
                applyTerrainStatDamage(state, def(i), TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo,
                                       t.terrFx, t.transFx, in.rolls);
            if (payOneSupply(state.units[size_t(def(i))])) result.defenderSupplyCost += 1;
            if (exchange == 1) broke[i] = defenderOutcome[i] != 0;  // exchange 2 writes no flag
        }
    }

    // The attacker's terrain pair, kind 4, and its supply -1 (48b2c6..48b2fe / 48ca2d..48ca65).
    void attackerTerrainAndSupply() {
        if (alive(att))
            applyTerrainStatDamage(state, att, TerrainDamageClass::kAttack, t.unitTypes, t.map, t.tileInfo,
                                   t.terrFx, t.transFx, in.rolls);
        if (payOneSupply(state.units[size_t(att)])) result.supplyCost += 1;
    }

    // 00463df0 for every defender (exchange 1: no broke-flag skip), only when the attacker held (AO 0;
    // 48b30a.. / 48cc9a..): a rout sets the slot to 2, stat7 (+0x74) <- 1 (the melee half of #52) and rolls
    // 004671a0(D, 0, 6). No store on a 00463f20 rout, a pre-fire rout or the attacker.
    void postVolleyRoutPass() {
        if (attackerOutcome != 0) return;
        for (size_t i = 0; i < n; ++i) {
            if (!active(i) || !alive(def(i))) continue;
            if (routCheck(state, def(i), att, t.unitTypes) == MoraleOutcome::kStandFast) continue;
            defenderOutcome[i] = 2;
            applyRoutCheckStore(state, def(i), t, in.rolls, in.rng);
            const auto pass = !spec.defendersFireFirst ? RoutPass::kRear :
                              exchange == 1 ? RoutPass::kOrdinary : RoutPass::kOrdinarySecond;
            applyRoutCheckHistory(state, state.units[size_t(def(i))], state.units[size_t(att)], pass);
        }
    }

    // 004974c0: the attacker leaves its cell (+0x8c/+0x90/+0x94 = -1); 0x519e74 keeps its setup hex
    // (ctx.attackerHex), which the defenders' retreat search flees.
    int liftedFromHex = -1;
    void liftAttacker() {
        liftedFromHex = state.units[size_t(att)].hexId;
        state.moveUnit(att, kLiftedHexId);
    }

    // DEVIATION (#125, original defect, not ported): the original runs each defender's 00463f20 against the
    // lifted attacker, so 00464f70 reads its hex as cell -1 (elevation 0, a zeroed terrain record) and the
    // attacker-as-shooter term reads cell -1 / -101 (combat.md Stage 16 T1 Q15). The port puts the attacker
    // back on the hex it was lifted from for the check alone, then lifts it again, so the retreat
    // resolution and the relocation still see it off the board.
    MoraleOutcome retreatCheckWithAttackerOnBoard(int d) {
        const bool lifted = state.units[size_t(att)].hexId == kLiftedHexId &&
                            !(in.testSeam && in.testSeam->originalLiftedRetreatCheck);
        if (lifted) state.moveUnit(att, liftedFromHex);
        const MoraleOutcome outcome = retreatCheck(state, d, att, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                                   t.tileInfo, t.map, in.rolls.difficulty, spec.coverRearState);
        if (lifted) state.moveUnit(att, kLiftedHexId);
        return outcome;
    }

    // Per defender in slot order (48b4c0.. / 48ce50..): a slot still 0 takes 00463f20 (against the attacker
    // on its hex, the #125 deviation above); a non-zero slot goes through 00498be0 (a 2 collapses first)
    // and may become 5. Each defender is resolved before the next is checked. A routed defender's
    // 00497760 runs inside resolveDefenderSlotOutcome, with the attacker lifted, so a fled D0 can free or
    // block a hex for D1 (pins-rout-body.md §7). A defender at 0 men left the board when its men
    // reached 0 (port bound 4): a destroy with no check. The found branch's supply credit is gated on
    // [0x4f9ef8] (498efd), which only 0048e740 writes; a melee reads the last ranged attack's flag. Port bound:
    // taken as 0, as for 497c21 (rout_flight.cpp, the no-path removal).
    void resolveDefenders() {
        for (size_t i = 0; i < n; ++i) {
            if (!active(i)) continue;
            const int d = def(i);
            if (!alive(d)) {
                recordDefenderOutcome(in, result, d, nullptr);
                continue;
            }
            if (defenderOutcome[i] == 0) defenderOutcome[i] = static_cast<int>(retreatCheckWithAttackerOnBoard(d));
            // 48b5ae / 48cf46 and 48c1bb / 48db5d, once per held exchange.
            const auto& defender = state.units[size_t(d)];
            if (defenderOutcome[i] == 0) {
                applyHoldHistory(state, defender);
            } else {
                // 48b519..48b576 / 48ceaf..48cf0d. Settle before a trapped
                // defender becomes slot 5 or the retreat stores morale.
                const bool rout = defenderOutcome[i] == 2;
                const auto& attacker = state.units[size_t(att)];
                if (spec.defendersFireFirst) {
                    applyBreakLoss(state, defender, rout);
                    applyBreakWin(state, attacker, rout);
                } else {
                    applyBreakWin(state, attacker, rout);
                    applyBreakLoss(state, defender, rout);
                }
            }
            const DefenderSlotResolution r =
                resolveDefenderSlotOutcome(state, d, defenderOutcome[i], ctx.attackerHex, ctx.targetHex, t,
                                           in.rolls, /*sameSide=*/false);
            defenderOutcome[i] = r.slotOutcome;
            // DEVIATION (#64, #224): trapped and early-deleted units sit out exchange 2.
            // Like other flagged slots they also skip 0048c510's exchange-2 tail (48dd58).
            if (recordDefenderOutcome(in, result, d, &r.morale) && exchange == 1) broke[i] = true;
        }
    }

    // 0048aba0 draws defender fire per active slot, then the attacker fires once.
    // 0048c510 reverses the volleys. Both visit zero-men slots. Leader rolls on the
    // attacker stop at the first hit (R3), those on defenders run per shot. After
    // the volleys, each kind-6 store draws N times (00466cf0), before settleExchange
    // runs the retreat searches in slot order (combat.md Stage 16 R5).
    void runExchange(int which) {
        exchange = which;
        if (spec.defendersFireFirst) {  // 0048aba0 (B3 first table)
            computeDefenderFire();
            refreshUnbrokenDefenders();
            predictDefenders();
            defendersVolley();
            refreshAttacker();
            defendersTerrainAndSupply();
            ratchetAttacker();
            attackersVolley();
            refreshDefenders();
            attackerTerrainAndSupply();
        } else {  // 0048c510 (B3 second table)
            refreshUnbrokenDefenders();
            predictDefenders();
            if (exchange == 1) setBrokeFlags();  // 48c74f..48c77b
            ratchetAttacker();
            attackersVolley();
            refreshDefenders();
            attackerTerrainAndSupply();
            computeDefenderFire();
            defendersVolley();
            refreshAttacker();
            defendersTerrainAndSupply();
        }
        result.attackerSlotOutcome = attackerOutcome;
        postVolleyRoutPass();
        applyAttackerOutcome();
        if (attackerOutcome != 0) {
            // 48b411..48b486 / 48cda3..48ce1a. The out flags count even in
            // exchange one. In exchange two the loss follows CR 0x18.
            const bool rout = attackerOutcome == 2;
            applyBreakLoss(state, state.units[size_t(att)], rout);
            for (size_t i = 0; i < n; ++i)
                if (!broke[i]) applyBreakWin(state, state.units[size_t(def(i))], rout);
        }
    }

    // The attacker outcome block before the lift (48b3c4.. / 48cd46..): a non-zero slot will relocate; a 2
    // writes formation 0 and +0xac -- 2 in 0048aba0 (48b3e2 / 48b403), and in 0048c510 the cell
    // [0x519e48 + 4n] (48cd6d / 48cd95): with two defenders defender 0's men lost to the attacker's volley,
    // with one the second-attacker slot's outcome, 0 in the port (owner ruling 3, port bound 2). The slot
    // itself stays 2.
    // Exchange 2 (48bfcd / 48d986) stores the slot itself, 2, in both wrappers (48d9ad is not indexed), and
    // 0048aba0 then applies CR 0x18 (48c006): history stat += 004685c0(A0, 9) = -3, clamped to [-20, 15]
    // (0048f760). It is the only live CR 0x18 site (spec B12).
    void applyAttackerOutcome() {
        if (attackerOutcome != 2) return;
        BattleUnit& a = state.units[size_t(att)];
        a.formation = 0;
        if (exchange == 2 || !spec.routStoreReadsSlotQuirk)
            a.outcomeCode = kOutcomeRouted;
        else
            a.outcomeCode = n == 2 ? defenderMenLost[0] : 0;
        if (exchange == 2 && spec.historyRoutRuleInExchange2) a.historyStat = std::clamp(a.historyStat - 3, -20, 15);
    }

    // Spec B10, after every defender's resolution: a non-zero attacker slot relocates (00498990); a held
    // attacker captures an emptied hex (dug-in cleared, 00497550 onto the target, whose owner byte becomes
    // the attacker's side through 00412950, no VP; task-time pin B10 (1)); on a still-held hex a Charge
    // re-places the attacker on its own hex for exchange 2 (`allowExchange2`), anything else relocates.
    // Returns true when exchange 2 follows.
    bool decideAfterExchange(bool allowExchange2) {
        BattleUnit& a = state.units[size_t(att)];
        if (attackerOutcome == 0 && state.unitsAt(ctx.targetHex).empty()) {
            a.dugIn = false;
            state.placeUnitInRosterOrder(att, ctx.targetHex);  // also takes the hex's ownership
            // 48b643 / 48cfdb and 48c250 / 48dbf2 precede the tail's VP addition.
            const auto vp = state.vpPairAt(t.map, ctx.targetHex);
            applyAdvanceHistory(state, a, vp[0] + vp[1] != 0);
            result.captured = true;
            return false;
        }
        if (attackerOutcome == 0 && allowExchange2 && ctx.opts.chargeAccepted()) {
            state.placeUnitInRosterOrder(att, ctx.attackerHex);
            return true;
        }
        // Kind 10 precedes relocation even if the attacker can stay put.
        applyOrderHistory(state, a, -2);
        const MoraleOutcomeResult moved =
            relocateBrokenAttacker(state, att, attackerOutcome, ctx.attackerHex, ctx.targetHex, t, in.rolls);
        result.supplyCaptured[1] += moved.supplyCaptured;  // counter 1: 6026d0
        recordRoutFlight(in, result, att, moved.flight);
        if (moved.kind != CombatOutcomeKind::kNone) {
            result.attackerOutcomeKind = moved.kind;
            result.attackerRetreatHexId = moved.retreatHexId;
        }
        if (moved.kind == CombatOutcomeKind::kRout) attackerOutcome = 2;  // 498a7b: step 3 forced the slot
        return false;
    }

    // After the attacker's slot and the defenders are settled: lift, resolve, decide. A dead attacker (0 men,
    // evicted at once by the port, port bound 4) is not lifted or moved.
    bool settleExchange(bool allowExchange2) {
        const bool attackerAlive = alive(att);
        if (attackerAlive) liftAttacker();
        resolveDefenders();
        if (!attackerAlive) return false;
        const bool exchange2 = decideAfterExchange(allowExchange2);
        result.attackerSlotOutcome = attackerOutcome;
        return exchange2;
    }
};

}  // namespace

void resolveMeleeAttack(MeleeContext& ctx) {
    AttackStepInputs& in = ctx.in;
    BattleState& state = in.state;
    AttackResult& result = ctx.result;
    const int att = ctx.attackerIdx;
    if (ctx.defenders.empty()) return;  // melee always has a target; defensive only

    MeleeExchange exchange(ctx);
    exchange.runExchange(1);
    result.exchanges = 1;
    ctx.tailDefenders = ctx.defenders;  // the exchange-1 tails (48b766, 48d0fe) visit every slot
    const bool again = exchange.settleExchange(/*allowExchange2=*/true);
    result.defenderOutAfterFirst = exchange.broke;
    if (again) {
        // Exchange 2 (spec B11, task-time pin R7): the same steps with H, the unflagged defenders and the
        // x1.25 cavalry term, then the second gate without the Charge row. There is never a third.
        exchange.runExchange(2);
        result.exchanges = 2;
        exchange.settleExchange(/*allowExchange2=*/false);
        // 0048c510's exchange-2 tail (48dd0a) skips the flagged defenders; 0048aba0's (48c361) does not.
        if (ctx.spec.exchange2TailSkipsFlagged) {
            ctx.tailDefenders.clear();
            for (size_t i = 0; i < exchange.n; ++i)
                if (!exchange.broke[i]) ctx.tailDefenders.push_back(ctx.defenders[i]);
        }
    }

    // L == 1 -> 0040c920(target hex) (48b6f6, 48c2ef, 48d08e, 48dca1; #61): a capture ruins forts and strips
    // abatis before the tail refresh below reads the attacker's terrain.
    if (result.captured) captureWorks(state, in.tables.map, in.tables.tileInfo, in.tables.transFx, ctx.targetHex);

    // 0045a7b0(target hex) (48b704, 48c2fd, 48d09c, 48dcb1; #60): every melee and Charge, after 0040c920.
    addMeleeAttackVp(state, in.tables.map, ctx.targetHex);

    // 0048f7a0 (48b716, 48c30f, 48d0ae, 48dcc2) samples the report's Firepower row before that refresh.
    ctx.in.firepowerAfter = reportFirepowerSums(ctx.in, ctx.defenders);

    // Every tail's stat9 refresh (48b726/48b743, 48c31f/48c33c, 48d0be/48d0db, 48dcd1/48dcec; audit F1):
    // 00496e00 runs CR 0x1d on each defender whose out flag is clear (496e4b), then CR 0x1c on A0, at their
    // final hexes and stats. A 0-men unit is skipped (port bound 4).
    for (size_t i = 0; i < exchange.n; ++i)
        if (!exchange.broke[i] && state.units[size_t(ctx.defenders[i])].men > 0)
            refreshUnitMorale(state, ctx.defenders[i], ctx.in.tables);
    if (state.units[size_t(att)].men > 0) refreshUnitMorale(state, att, ctx.in.tables);

    // 00462190 walks the defender slots once, reading each slot's men-lost accumulator (0x519e50 + 4i), which
    // spans both exchanges.
    for (size_t i = 0; i < exchange.n; ++i) {
        ctx.defenderCasualtiesByIdx.emplace_back(ctx.defenders[i], exchange.defenderMenLost[i]);
        result.defenderSlotOutcome[i] = exchange.defenderOutcome[i];  // and each slot's final outcome (F6)
    }

    // The wrapper tail (48d1fa / 48d20a): an attacker whose +0xac is 5 (only reachable through the 48cd74
    // quirk value) is deleted by 0046c670 -- off the board, men 0, no casualty tally (task-time pin).
    BattleUnit& attacker = state.units[size_t(att)];
    if (attacker.outcomeCode == kOutcomeRemoved && attacker.men > 0) {
        ctx.in.menBeforeRemoval.emplace_back(att, attacker.men);  // 00462190 (48d0a6) reads them first
        // 0046c670's 004ae1d0 records its full men in its org (#172; pins-gaps §2.6, plan choice 5: faithful).
        attacker.menAtRemoval = attacker.men;
        state.evictUnit(att);
        attacker.men = 0;
        state.sortStacksByRoster();  // 48d1fa / 48d20a -> 46c7d0
        result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    }
}

}  // namespace cwg2
