#include "shell/screens/battle_screen_input.h"

#include <algorithm>

#include "rules/ai_planner.h"  // aiShouldCharge -- Stage 11 Task 6's own AI charge decision
#include "rules/battle_state.h"
#include "shell/combat_log.h"
#include "shell/sfx_player.h"

namespace cwg2 {

std::optional<std::string> BattleScreenInput::voiceForUnit(int unitIdx, SoundFxAction action) const {
    const BattleUnit& unit = model_.state.units[size_t(unitIdx)];
    const int unitTypeId = unitTypeIdOf(unit, model_.set.roster);
    return soundFx_.selectVoice(unitTypeId, unit.formation, action);
}

void BattleScreenInput::playUnitVoice(int unitIdx, SoundFxAction action) {
    if (!sfx_) return;
    if (const auto wav = voiceForUnit(unitIdx, action)) sfx_->play(*wav);
}

void BattleScreenInput::playRow(size_t rowIndex) {
    if (!sfx_) return;
    if (const std::string* wav = soundFx_.rowFilename(rowIndex)) sfx_->play(*wav);
}

void BattleScreenInput::rejectHint(const std::string& reason, const std::string& fallback) {
    // Wave 8 Task R fix: a complete no-op when the acting side is
    // AI-controlled (model_.state.currentSide, read fresh every call --
    // every caller here already only runs for the current side's own unit,
    // matching issueAttackOrder/issueMoveOrder/etc.'s own currentSide gate).
    // This is the ONE centralized funnel every order-rejection lane already
    // uses (this function's own header comment: move/formation/dig-in/attack,
    // 4 call sites), so gating it HERE covers all four at once rather than
    // repeating the check at each call site -- the owner's playtest bug was
    // reported against the attack lane specifically, but the AI driver's own
    // fallback chain (ai_turn_driver.cpp's tryRelocate/devIssueDigIn) can
    // reach a REJECTED move or dig-in too when every fallback in turn comes
    // up empty, and that rejection funnels through this SAME function --
    // caught by a mutation-teeth regression run on the attack-lane fix
    // (an AI-half unlimber-gate rejection test's own dig-in fallback left a
    // stray "Cannot dig in here" hint visible before this widened gate).
    if (model_.aiControlled[size_t(model_.state.currentSide)]) return;
    hud_.setMapHint(reason.empty() ? fallback : reason);
    playRow(kSoundFxNoSirRow);
}

void BattleScreenInput::handleMapRightClick(int x, int y) {
    if (!camera_) return;
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    // A negative col/row is one of pixelToHex's virtual edge-softening cells
    // (hex_geometry.h) -- "no real hex", never selectable.
    if (!hex || hex->col < 0 || hex->row < 0) return;

    const std::vector<int>& occupants = model_.state.unitsAt(hex->col * 100 + hex->row);
    if (occupants.empty()) return;  // battlefield.md: empty hex does NOT clear selection

    // Repeat right-click on a stack cycles to the occupant AFTER the current
    // selection (wrapping); any other click (nothing selected yet, or the
    // current selection isn't one of this hex's occupants) selects the
    // hex's first occupant.
    size_t nextIdx = 0;
    if (model_.selectedUnit) {
        const auto it = std::find(occupants.begin(), occupants.end(), *model_.selectedUnit);
        if (it != occupants.end())
            nextIdx = (static_cast<size_t>(it - occupants.begin()) + 1) % occupants.size();
    }
    model_.selectedUnit = occupants[nextIdx];
    noteSelection(model_.state.units[size_t(*model_.selectedUnit)].side, *model_.selectedUnit);
    recomputeMoveRange();  // Stage 6 Task 8: new selection -> new shading
}

void BattleScreenInput::recomputeMoveRange() {
    if (model_.selectedUnit &&
        model_.state.units[size_t(*model_.selectedUnit)].side == model_.state.currentSide) {
        const int selIdx = *model_.selectedUnit;
        moveRange_ = legalMoves(model_.state, selIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_,
                                transFx_);
        // Stage 6 playtest bug 10 + pass 4: the enemy hexes this unit can
        // attack THIS TURN, so MapRenderer can leave them UNSHADED (attackable,
        // not greyed).
        //
        // PASS 4 REFINEMENT (owner's rule, authoritative): an enemy is
        // attackable iff the selected unit can attack it from its CURRENT hex
        // OR after MOVING to any hex in its move range -- "moved to and
        // attacked" reachability, not just current-position reach. The prior
        // reading probed canAttackHex from the unit's live position only, which
        // greyed every enemy a cavalry could clearly move next to and attack
        // this turn. Attacking after a move costs NO move points (canAttackHex
        // and resolveAttack gate on fired/supply, not MP -- attack spends
        // supply, combat.md CR-0xd; the original allowed Radford's move+attack),
        // so ANY hex in moveRange_ qualifies as a firing position.
        //
        // Reuses withinWeaponReach (the position half of rules::canAttackHex --
        // canAttackHex itself can't be called for a hypothetical position) over
        // moveRange_ (which ALWAYS contains the unit's current hex --
        // floodFillMoveRange seeds reached[unit.hexId]=0 -- so this one set is
        // exactly "current hex OR any move destination"), and keeps canAttackHex's GLOBAL
        // (position-independent) gates: a unit that has already fired or is out
        // of supply can't attack from anywhere -> empty set, matching the
        // original's attack/LOS flag only being set when the unit can fire.
        //
        // DELIBERATE GENERALIZATION (orders.md §3a): the original's §3a un-shade
        // is the +0x24 attack/LOS flag written ONLY by the artillery/naval
        // LOS-range setter (FUN_00433150), and it marks that unit's firing FAN
        // (a range of hexes), NOT enemy-occupied hexes -- for infantry/cavalry
        // melee the original writes no +0x24, so an adjacent enemy stays SHADED
        // in the original. This port un-shades every enemy the selected unit
        // can move-and-attack for ALL classes (melee included), so it un-greys
        // more than the original for melee. That's an intentional divergence
        // per the owner's playtest report -- see orders.md §3a's PORT
        // DIVERGENCE note.
        std::unordered_set<int> atk;
        const BattleUnit& sel = model_.state.units[size_t(selIdx)];
        // Wave 6 Task C (attack-eligibility centralization): the shading now
        // composes the EXACT SAME predicate the click lane's resolveAttack
        // preamble does -- rules::attackEligibilityFrom, which chains
        // canAttackHex's whole-set gates + the unlimber gate + withinWeaponReach
        // + the reform-to-line MP-cost preview + the terrain Attack-MP-cost
        // preview, all in the live path's own order (combat.h's own citation
        // has the full composition). PRIOR STATE (closed by this task): this
        // loop used to probe reach alone (withinWeaponReach over moveRange_),
        // so a unit that had moved down below its own reform/attack MP cost
        // still un-shaded a target the click then rejected -- the owner's
        // screenshot report. Every candidate firing hex now gets the FULL
        // eligibility check, not just a reach test, so "un-hatched" and
        // "the click on it succeeds" are the same predicate, not two.
        if (!sel.fired && sel.supply > 0) {  // canAttackHex's own whole-set gates -- re-checked per-hex
                                              // inside attackEligibilityFrom too; kept here only as an
                                              // outer early-exit so a fired/out-of-supply unit never
                                              // enters the per-enemy loop below at all.
            const int selRange = weaponIntCol(sel, weapons_, "Range", 0);
            // Move-and-attack applies ONLY to Range<=1 units (Stage 7 Task 9
            // Wave 2, owner bug #6, combat.h/withinWeaponReach's own citation):
            // Range<=1 dispatches through combat_DrlCanWeAttack (00491260),
            // which computes a real move-up path before firing -- Range>1
            // (true long-range/artillery) dispatches through FUN_00490430
            // instead, which has NO state_ComputeMovePath call at all and
            // tests reach from the unit's CURRENT hex only. Probing every hex
            // in moveRange_ for a long-range unit was the actual source of the
            // owner's "artillery appear to have actual infinite range" report
            // -- an artillery piece's own move range (many hexes) combined
            // with its own weapon Range around each of THOSE hexes balloons
            // the attackable set far beyond the weapon's real standoff cap.
            const bool canMoveAndAttack = selRange <= 1;
            for (const BattleUnit& u : model_.state.units) {
                if (u.side == model_.state.currentSide || u.men <= 0) continue;
                if (atk.count(u.hexId)) continue;  // one probe per occupied enemy hex
                bool reachable = false;
                if (canMoveAndAttack) {
                    // Origin ∈ moveRange_ always (seeded above), so one loop
                    // covers "fire from the current hex OR after a move". `cost`
                    // is the move-flood's own cumulative MP spent reaching `h`
                    // (movement.h's floodFillMoveRange) -- `sel.mp - cost` is
                    // exactly the MP left to pay the reform/attack combo from
                    // there, the SAME "mpRemainingAtFrom" attackEligibilityFrom
                    // asks for.
                    for (const auto& [h, cost] : *moveRange_) {
                        if (attackEligibilityFrom(model_.state, selIdx, h, sel.mp - cost, u.hexId, unitTypes_,
                                                  weapons_, model_.set.map, tileInfo_, terrFx_, transFx_)
                                .ok) {
                            reachable = true;
                            break;
                        }
                    }
                } else {
                    // Long-range: current position only, no move-up.
                    reachable = attackEligibilityFrom(model_.state, selIdx, sel.hexId, sel.mp, u.hexId, unitTypes_,
                                                       weapons_, model_.set.map, tileInfo_, terrFx_, transFx_)
                                    .ok;
                }
                if (reachable) atk.insert(u.hexId);
            }
        }
        attackRange_ = std::move(atk);
    } else {
        moveRange_.reset();
        attackRange_.reset();
    }
}

OrderResult BattleScreenInput::issueMoveOrder(int toHexId) {
    if (!model_.selectedUnit) return {false, ""};
    const int unitIdx = *model_.selectedUnit;
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // Orders can only be issued for the side whose half is live (same
    // currentSide framing as handleMapRightClick/mapHint's own citations).
    if (sel.side != model_.state.currentSide) return {false, ""};

    // A hex occupied by the enemy is an ATTACK target, not a move
    // destination (Task 10's own left-click path, orders.md/this task's own
    // brief: "enemy-occupied hexes NOT enterable as moves") -- left
    // completely inert here rather than attempted and rejected.
    const std::vector<int>& occupants = model_.state.unitsAt(toHexId);
    if (!occupants.empty() && model_.state.units[size_t(occupants[0])].side != model_.state.currentSide)
        return {false, ""};

    // Captured BEFORE executeMove (which itself calls computeMovePath again
    // internally) so the animation has the exact path actually walked even
    // though executeMove's own state mutation is immediate -- gameplay.md
    // §1's "NO preview... commits immediately", the animation is a purely
    // cosmetic replay of an already-committed order, not a deferred/queued
    // one.
    const std::vector<int> path = computeMovePath(model_.state, unitIdx, unitTypes_, model_.set.map,
                                                  tileInfo_, terrFx_, transFx_, toHexId);
    // Captured BEFORE executeMove moves the unit -- the animation's start hex
    // (path excludes the origin; the sprite sits here for the first dwell).
    const int originHex = sel.hexId;
    // Stage 8 W1-C: copied (not a reference) BEFORE executeMove -- `sel`
    // itself is a reference into model_.state.units, so reading
    // sel.outcomeCode AFTER the call below would already see the post-move
    // value (movement.cpp's own "cleared on a routed unit's next completed
    // move" write).
    const int outcomeCodeBefore = sel.outcomeCode;

    const OrderResult result = executeMove(model_.state, unitIdx, toHexId, unitTypes_, model_.set.map,
                                           tileInfo_, terrFx_, transFx_, &undo_);
    if (!result.ok) {
        // orders.md "Legality": state_ValidateMoveOrder plays the "No, sir"
        // rejection voice on ANY failure -- now wired (Stage 7 Task 6:
        // SfxPlayer/SoundFxTable exist), via the same centralized path every
        // other rejection here uses.
        //
        // DEFERRED, not silently dropped: orders.md's own "Exception" (§3
        // Legality) -- on the no-path-found branch specifically, a ranged
        // unit (equipped weapon range column >1) in formation state 1 gets
        // a MODAL (FUN_00483e50) instead of the plain rejection voice. This
        // port doesn't distinguish it: movement.cpp's rules layer has no
        // WEAPON.TXT plumbing (out of Task 8's own scope -- weapon range is
        // a combat-lane concept, Task 9/10's), and both this port's
        // rejection paths currently degrade to the SAME "hint + No_sir.wav"
        // outcome anyway, so the visible difference this exception is really
        // about doesn't exist here yet. Left for whoever wires WEAPON.TXT
        // range into rules/ (Task 9 or a fidelity pass) to add the modal
        // branch; the exact modal wording is itself unresolved in the RE
        // notes (orders.md: "not decoded text").
        rejectHint(result.reason, "No, sir");
        return result;
    }

    hud_.setUndoEnabled(!undo_.empty());
    recomputeMoveRange();  // Stage 6 Task 8: MP just spent -> shading shrinks
    if (!path.empty()) moveAnim_ = MoveAnimation{path, 0, 0.0, unitIdx, originHex};
    // state_ExecuteMoveOrder (0045c1e0, av.md's own caller-census entry):
    // Action 0=Movement, or 2=Rout when the moving unit's own `fleeing_unit`
    // param is set. This port's own persistent multi-turn flee driver was
    // never located (battle_state.h's own BattleUnit::fleeing citation:
    // "written by nothing... this field stays permanently false" until a
    // future RE pass finds it) -- reading it here rather than hardcoding
    // Movement keeps the seam open for that future driver (and Task 14's AI
    // executor) without this port inventing a trigger that doesn't exist
    // yet; today it always resolves to Movement in practice.
    playUnitVoice(unitIdx, sel.fleeing ? SoundFxAction::kRout : SoundFxAction::kMovement);
    // Stage 8 W1-C: logged AFTER the move fully resolves (sel.hexId/mp/
    // outcomeCode above already read the post-move values, sel being a live
    // reference into model_.state.units) -- only executed orders reach here,
    // matching logAttack's own "resolved, not merely attempted" posture.
    if (combatLog_) {
        combatLog_->logMove(model_.state.turn, model_.state.currentSide, unitIdx,
                            combatLogUnitLabel(model_, unitIdx), originHex, sel.hexId, sel.mp,
                            outcomeCodeBefore, sel.outcomeCode);
    }
    return result;
}

OrderResult BattleScreenInput::issueFormationToggle() {
    if (!model_.selectedUnit) return {false, ""};
    const int unitIdx = *model_.selectedUnit;
    if (model_.state.units[size_t(unitIdx)].side != model_.state.currentSide) return {false, ""};

    const OrderResult result = applyFormationToggle(model_.state, unitIdx, unitTypes_, model_.set.map,
                                                     tileInfo_, terrFx_, transFx_, &undo_);
    if (!result.ok) {
        rejectHint(result.reason, "");
        return result;
    }

    hud_.setUndoEnabled(!undo_.empty());
    // orders.md §3b: formation shifts the terrain-cost table's own lookup
    // axis -- the shading overlay must recompute, same as after a move.
    recomputeMoveRange();
    // input_ApplyFormationCommand (0044cee0, av.md): Action 1=FormationChange.
    // Read AFTER applyFormationToggle -- the voice matches the unit's NEW
    // (post-toggle) formation, the state a live player just switched into.
    playUnitVoice(unitIdx, SoundFxAction::kFormationChange);
    return result;
}

OrderResult BattleScreenInput::issueDigIn() {
    if (!model_.selectedUnit) return {false, ""};
    const int unitIdx = *model_.selectedUnit;
    if (model_.state.units[size_t(unitIdx)].side != model_.state.currentSide) return {false, ""};

    // Stage 9 Task 11: the real Prefs::difficulty + turn-schedule day-phase
    // boost (setPaths/setPrefs's own citation) -- was RestDigInStatParams{}'s
    // literal difficulty-0/day-phase-0 defaults, a disclosed pre-existing gap
    // (orders.h's own RestDigInStatParams citation) this task pays off.
    const RestDigInStatParams stat{difficultyForRules(), dayPhaseBonusForRules()};
    const OrderResult result = applyDigIn(model_.state, unitIdx, unitTypes_, model_.set.map, tileInfo_,
                                          terrFx_, transFx_, weapons_, rng_, stat, &undo_);
    if (!result.ok) {
        rejectHint(result.reason, "");
        return result;
    }

    hud_.setUndoEnabled(!undo_.empty());  // orders.h: applyDigIn CLEARS undo_ on success
    recomputeMoveRange();  // MP just zeroed -> everything shades
    // input_ApplyDigInCommand (0044cda0, av.md): Action 5=Digin.
    playUnitVoice(unitIdx, SoundFxAction::kDigin);
    return result;
}

std::optional<BattleScreenInput::RestModalRequest> BattleScreenInput::prepareRestModal() const {
    if (!model_.selectedUnit) return std::nullopt;
    const int unitIdx = *model_.selectedUnit;
    const BattleUnit& unit = model_.state.units[size_t(unitIdx)];
    if (unit.side != model_.state.currentSide) return std::nullopt;

    const WeaponSupplyInfo weapon = weaponSupplyInfo(unit, weapons_);
    const auto ladder = resupplyLadder(model_.state, unit, model_.set.map, weapon);
    return RestModalRequest{model_.state.supplyPool[size_t(unit.side)], ladder};
}

std::optional<int> BattleScreenInput::resolvePanelUnit(int side) const {
    // Stage 10 Task 12 fix round (spec review MAJOR), shared by
    // prepareManualRally() and armCharge() (Stage 11 Task 5 fold -- both
    // used to carry this identical 4-line block): the panel click targets
    // the unit the CLICKED PANEL is showing (battle_hud.h's own
    // noteSelection/lastSelected citation -- "each [panel] persists
    // independently -- selecting an enemy unit fills the right panel and
    // leaves the left alone"), NOT model_.selectedUnit. model_.selectedUnit
    // is a single GLOBAL cross-side cursor a right-click on ANY hex moves
    // (handleMapRightClick), regardless of which panel is later clicked --
    // resolving from it let a routed unit's own panel go silently inert the
    // moment the player right-clicked an enemy to inspect it (repro: select
    // the routed unit -> right-click an enemy -> click the STILL-routed
    // unit's own panel -> no gesture, since model_.selectedUnit now names
    // the enemy). hud_.lastSelected(side) is, by construction, always a
    // `side` unit when set (noteSelection is only ever called with a unit's
    // OWN side, battle_hud.h's own citation) -- the same invariant an older
    // `unit.side != side` guard used to enforce is now structural, not a
    // separate check. Bounds-checked the same defensive way drawUnitPanel()
    // reads this same field (a stale/out-of-range index degrades to
    // "nothing shown" there, "no gesture" here -- never a crash).
    const std::optional<int> shown = hud_.lastSelected(side);
    if (!shown || *shown < 0 || size_t(*shown) >= model_.state.units.size()) return std::nullopt;
    return shown;
}

std::optional<BattleScreenInput::ManualRallyRequest> BattleScreenInput::prepareManualRally() const {
    const std::optional<int> shown = resolvePanelUnit(model_.state.currentSide);
    if (!shown) return std::nullopt;
    const int unitIdx = *shown;
    const BattleUnit& unit = model_.state.units[size_t(unitIdx)];
    // input_HandleUnitActionClick's own outcomeCode==2 top-level branch: a
    // routed panel unit is this gesture (Rally); a NON-routed one is the
    // sibling branch armCharge() answers instead (Stage 11 Task 5) -- this
    // method only ever resolves the Rally question, so a non-routed unit is
    // simply "no gesture" here, not a refusal.
    if (!isRouted(unit)) return std::nullopt;

    ManualRallyRequest req;
    req.unitIdx = unitIdx;
    req.unitName = combatLogUnitLabel(model_, unitIdx);
    req.plan = planManualRally(model_.state, unitIdx, unitTypes_, weapons_, terrFx_, transFx_, tileInfo_,
                               model_.set.map);
    return req;
}

bool BattleScreenInput::armCharge() {
    // Stage 11 Task 5 [RE 00417d20:29-41]: the NON-routed branch, entered
    // only once the routed/Rally branch has already been ruled out --
    // BattleScreen's own panel-click dispatch tries handleManualRallyClick
    // FIRST (its own prepareManualRally() already returns nullopt for a
    // non-routed unit, matching the pin's own top-level branch order), so by
    // the time this runs the panel's own displayed unit is known not to be
    // routed; the isRouted() check below is defense-in-depth for a direct
    // caller (e.g. a test), not load-bearing dispatch order.
    const int side = model_.state.currentSide;
    const std::optional<int> shown = resolvePanelUnit(side);
    if (!shown) return false;
    const int unitIdx = *shown;
    const BattleUnit& unit = model_.state.units[size_t(unitIdx)];
    if (isRouted(unit)) return false;
    if (unit.mp <= 1) return false;
    const int chargeCol = findColumn(unitTypes_, "Charge?");
    if (cellIntAt(unitTypes_, unit.unitTypeIdx, chargeCol, 0) == 0) return false;

    // Idempotent by construction (set true, not toggled): a second click on
    // an already-armed unit re-plays the Charge voice and leaves the flag
    // exactly as armed as before. This port's own simplified reading of the
    // pin's raw compact/expanded-view (`DAT_005286c8[panel*3]==1/==2`) split
    // -- this port's panel click has no such split (the "Toggle Unit Data"
    // expanded view here toggles on a SEPARATE stat-sub-rect click,
    // battle_hud.h's own expandedView() citation, not the whole-panel click
    // this gesture answers), so there is no second click-meaning to
    // reproduce; every panel click on an eligible unit arms it.
    chargeArmed_[size_t(side)] = true;
    hud_.setChargeArmed(side, true);  // push the render-state mirror -- see its own citation
    playUnitVoice(unitIdx, SoundFxAction::kCharge);
    return true;
}

AttackResult BattleScreenInput::resolvePendingChargeAttack(bool yes) {
    if (!pendingChargeAttack_) return {};
    const PendingChargeAttack pending = *pendingChargeAttack_;
    pendingChargeAttack_.reset();
    if (!yes) return {};  // orders.md's own "on modal No, nothing" reading -- no state change, no log
    return issueAttackOrderExecute(pending.unitIdx, pending.toHexId, pending.choice, /*charge=*/true,
                                   pending.plan.rollsUsed);
}

AttackResult BattleScreenInput::finalizeAttack(int unitIdx, int toHexId, StackTargetChoice choice, bool charge,
                                               int chargeRolls) {
    // Stage 9 Task 11: the real Prefs::difficulty + turn-schedule day-phase
    // boost (setPaths/setPrefs's own citation), threaded into resolveAttack's
    // own per-attack org/health decrement package AND (transitively, via
    // resolveAttack's internal prepareAttackFormation call, combat.cpp) the
    // melee-reform formation-fatigue decrement -- was resolveAttack's own
    // literal-0 defaults, combat.h's own resolveAttack citation's disclosed
    // pre-existing gap, now paid off.
    // Stage 11 Task 5: `charge`/`chargeRolls` -- the ALREADY-DECIDED Charge
    // outcome (issueAttackOrderWithChoice's own citation has the full
    // decision; this method only forwards it into AttackOptions, same as
    // `choice` above).
    AttackOptions opts;
    opts.choice = choice;
    opts.difficulty = difficultyForRules();
    opts.timeOfDayBonus = dayPhaseBonusForRules();
    opts.charge = charge;
    opts.chargeRolls = chargeRolls;
    const AttackResult result = resolveAttack(model_.state, unitIdx, toHexId, unitTypes_, weapons_, terrFx_,
                                              transFx_, tileInfo_, model_.set.map, rng_, &undo_, opts);
    if (result.ok) {
        hud_.setUndoEnabled(!undo_.empty());  // resolveAttack CLEARS undo_ on success (gameplay.md §5)
        recomputeMoveRange();  // the attacker's MP/fired state changed -- shading follows
        // av.md's combat-sound-timing citation: sound plays BEFORE the result
        // modal (gameplay.md §2's own pin) -- resolveAttack has already run
        // (this port resolves the whole attack synchronously, unlike the
        // original's own casualties-after-sound sequencing), so "before the
        // modal" is this port's own faithful equivalent: play here, in
        // finalizeAttack, before returning to the caller that opens
        // presentAttackResult's modal.
        //
        // Action 3=Attack (0048aba0/c510/dee0, the three live ordinary
        // wrappers, av.md's caller census) always plays. Action
        // 7=ArtyShellImpact is the FUN_00490430/00496490 3-then-7 pairing --
        // exclusive to the long-range/artillery-duel path in the original,
        // which this port has no separate code path for (one unified
        // resolveAttack). Attempting the lookup unconditionally and relying
        // on SoundFxTable::selectVoice's own miss (no row) is DATA-gated
        // instead: SOUNDFX.TXT only defines Action 7 rows for the artillery/
        // naval unit-type ids (1006-1012, corpus-verified, soundfx_test.cpp)
        // -- equivalent to, and more precise than, inventing a separate
        // weapon-range/class heuristic this port would otherwise need.
        playUnitVoice(unitIdx, SoundFxAction::kAttack);
        playUnitVoice(unitIdx, SoundFxAction::kArtyShellImpact);
        // Stage 11 Task 5: one CHARGE| line per COMMITTED charge (mirroring
        // logRally's own "only executed orders reach here" posture,
        // combat_log.h's own logCharge citation) -- gated on
        // `result.charged`, NOT the `charge` parameter above, so a charge
        // requested against a Range>1/short-no-return dispatch (which
        // resolveAttack silently ignores, AttackOptions::charge's own
        // citation) never logs. `chargeRolls` is this method's own parameter
        // -- the ONE place both the free-charge path (issueAttackOrderWithChoice,
        // rollsUsed=0) and the confirmed-Yes replay (resolvePendingChargeAttack,
        // rollsUsed=plan.rollsUsed) already have the right value in scope,
        // rather than trying to recover it from the returned AttackResult
        // (chargeCost alone doesn't invert to a roll count, the unit-zero
        // pricing quirk's own citation). `pool` is moralePool[this unit's
        // side] AFTER resolveAttack's own debit.
        if (result.charged) {
            if (combatLog_) {
                combatLog_->logCharge(model_.state.turn, model_.state.currentSide, unitIdx,
                                      combatLogUnitLabel(model_, unitIdx), chargeRolls, result.chargeCost,
                                      model_.state.moralePool[size_t(model_.state.units[size_t(unitIdx)].side)]);
            }
        }
    } else {
        // The out-of-range rejection hint (gameplay.md §2's verbatim string, or
        // resolveAttack's own reason when it has one). Set here rather than at each
        // caller: the map hint is neither read nor invalidated by the move-and-attack
        // rollback, so that branch just does its undo housekeeping afterwards.
        // rejectHint itself is a no-op for an AI-controlled acting side (Wave 8
        // Task R fix, its own citation) -- an AI-issued rejection must be a
        // complete no-op presentation-wise, matching presentAttackResult's own
        // sibling gate on the modal (battle_screen.cpp) -- both halves of
        // "modal + hint + beep" the owner's playtest bug report covers.
        rejectHint(result.reason, "Sir, there is no chance of attacking that enemy at this range.");
    }
    return result;
}

std::optional<int> BattleScreenInput::selectApproachHex(int unitIdx, int targetHexId, int weaponRange) const {
    if (!moveRange_) return std::nullopt;
    const int selHex = model_.state.units[size_t(unitIdx)].hexId;
    std::optional<int> best;
    int bestCost = 0;
    for (const auto& [h, cost] : *moveRange_) {
        if (h == selHex) continue;  // the current hex is already known out of reach (caller's branch)
        if (!withinWeaponReach(h, targetHexId, weaponRange)) continue;
        // Nearest-by-path-cost firing position, ties broken by lowest hexId for
        // determinism. FLAGGED DIVERGENCE from the pin: 00416c10:106 takes the
        // PENULTIMATE hex of state_ComputeMovePath's single path to the target
        // (`aiStack_4b8[local_580]` = path[numSteps-2], the last hex before the
        // enemy-occupied target). This port cannot path ONTO the enemy hex --
        // computeMovePath/legalMoves hard-block enemy-occupied destinations
        // (movement.h) -- so it cannot read that exact penultimate hex; it picks
        // instead the cheapest-to-reach hex that is itself within weapon reach of
        // the target (the SAME firing position the pass-4 shading already treats as
        // attackable). For the common melee/short-range case the cheapest such hex
        // coincides with the pathfinder's penultimate step; a future pass wanting
        // byte-exact parity would need a computeMovePath variant that paths to an
        // adjacency OF the target rather than the target itself.
        if (!best || cost < bestCost || (cost == bestCost && h < *best)) {
            best = h;
            bestCost = cost;
        }
    }
    return best;
}

bool BattleScreenInput::attackWouldExecute(int attackerIdx, int targetHexId) const {
    // Wave 6 Task C: now a thin caller of the SAME attackEligibilityFrom
    // predicate the shading overlay uses (recomputeMoveRange's own citation),
    // probed at the attacker's CURRENT hex/MP -- battle_screen_input.h's own
    // citation on why this stays current-hex-only (move-and-attack is a
    // caller-level decision, upstream of this probe). attackEligibilityFrom
    // is READ-ONLY (composes computeAttackFormationPreview/
    // computeAttackMpCostPreview, neither of which mutates), so the scratch
    // BattleState copy this function used to need (to keep
    // prepareAttackFormation's real reform-MP mutation from leaking into
    // model_.state before a human answers the stack-choice modal) is gone --
    // there is no mutation left to protect against.
    const BattleUnit& atk = model_.state.units[size_t(attackerIdx)];
    return attackEligibilityFrom(model_.state, attackerIdx, atk.hexId, atk.mp, targetHexId, unitTypes_, weapons_,
                                 model_.set.map, tileInfo_, terrFx_, transFx_)
        .ok;
}

std::optional<StackTargetChoice> BattleScreenInput::resolveOrDeferStackChoice(int unitIdx, int toHexId) {
    // Wave 6 Task A: the modal may only be offered for an attack that will
    // actually EXECUTE -- see attackWouldExecute's own citation. A doomed
    // attack (e.g. a limbered artillery piece, unlimber-gate-rejected) skips
    // straight to kNone below, same as "no modal applies at all" -- the
    // caller's own finalizeAttack/resolveAttack call re-derives and surfaces
    // the real rejection.
    if (!attackWouldExecute(unitIdx, toHexId)) return StackTargetChoice::kNone;

    const StackChoiceModal which = stackChoiceRequired(model_.state, unitIdx, toHexId, unitTypes_, weapons_);
    if (which == StackChoiceModal::kNone) return StackTargetChoice::kNone;

    const int side = model_.state.units[size_t(unitIdx)].side;
    if (model_.aiControlled[size_t(side)]) {
        // AI never opens a modal (same gating pattern ai_turn_driver.cpp
        // already uses elsewhere, e.g. bulk resupply) -- passes the pinned
        // constant explicitly [RE FUN_00477660 case 0x69->kBothUnits /
        // 0x68->kJustCombat] rather than relying on kNone's own identical
        // fallback, for clarity/testability at the call site.
        return which == StackChoiceModal::kFishInBarrel ? StackTargetChoice::kBothUnits
                                                          : StackTargetChoice::kJustCombat;
    }
    // Human: stash and defer -- BattleScreen notices pendingStackChoiceAttack()
    // and opens the matching modal; resolvePendingStackChoiceAttack replays
    // this same attack once the human answers.
    pendingStackChoiceAttack_ = PendingStackChoiceAttack{unitIdx, toHexId, which};
    return std::nullopt;
}

AttackResult BattleScreenInput::resolvePendingStackChoiceAttack(StackTargetChoice choice) {
    if (!pendingStackChoiceAttack_) return {};
    const PendingStackChoiceAttack pending = *pendingStackChoiceAttack_;
    pendingStackChoiceAttack_.reset();
    return issueAttackOrderWithChoice(pending.unitIdx, pending.toHexId, choice);
}

AttackResult BattleScreenInput::issueAttackOrder(int toHexId) {
    if (!model_.selectedUnit) return {};
    const int unitIdx = *model_.selectedUnit;
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // Orders can only be issued for the side whose half is live (same
    // currentSide framing as issueMoveOrder/handleMapRightClick's own
    // citations).
    if (sel.side != model_.state.currentSide) return {};

    // Wave 5 Task M: checked BEFORE any move-and-attack repositioning,
    // matching the original's own architecture -- combat_DrlCanWeAttack/
    // FUN_00490430 both run as part of the LEGALITY check, upstream of any
    // move-up command. nullopt means a human must answer a modal first;
    // stashed already, this click is done.
    const std::optional<StackTargetChoice> choice = resolveOrDeferStackChoice(unitIdx, toHexId);
    if (!choice) return {};
    return issueAttackOrderWithChoice(unitIdx, toHexId, *choice);
}

AttackResult BattleScreenInput::issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice) {
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    const int side = sel.side;
    const int range = weaponIntCol(sel, weapons_, "Range", 0);

    // Stage 11 Task 5 (orders.md "1b. Charge"): the Charge decision -- read
    // BEFORE clearing, since clearing must still happen even when the flag
    // was already false or Range>1 rules Charge out entirely ("any attack by
    // the unit clears" -- a stale arm must never survive an unrelated
    // attack). `range<=1` mirrors combat.h's own AttackOptions::charge gate
    // (a Range>1/short-no-return attacker "zeroes the option at wrapper
    // entry" -- there is no point even asking planCharge for a dispatch that
    // will ignore the option regardless).
    const bool wasArmed = chargeArmed(side);
    clearChargeArmed(side);

    // Stage 11 Task 6 (orders.md "AI verdict"): the AI seat's OWN charge
    // decision -- `ai_DrlShouldCharge`/`FUN_004373d0`, the executor-side
    // analog of the human's `armCharge()` panel gesture (which can never be
    // true for an AI-controlled side to begin with -- `wasArmed`'s own
    // citation above). Melee-only (`range<=1`, same gate `wasArmed` is
    // already checked against just below -- Charge is melee-only by
    // construction, `0048e740`/`0048dee0`'s own unconditional
    // `g_HthcfMode=0` at entry, orders.md's own Flow step 7 citation).
    // `!wasArmed` is defensive symmetry, not load-bearing (the two are
    // mutually exclusive by construction: `chargeArmed_` is only ever set
    // via a human panel click, gated `!aiControlled` at BattleScreen's own
    // dispatch).
    const bool aiWantsCharge = !wasArmed && model_.aiControlled[size_t(side)] && range <= 1 &&
        aiShouldCharge(model_.state, unitIdx, toHexId, unitTypes_, weapons_);

    if ((wasArmed || aiWantsCharge) && range <= 1) {
        // fromHexId: the SAME move-and-attack approach-hex gate
        // issueAttackOrderExecute's own citation documents below, computed
        // HERE too -- planCharge needs to know, BEFORE dispatch, which hex
        // the charger will actually be standing on (orders.md's own Flow
        // step 5, `DAT_004f9ed4` "the penultimate move-path hex" citation),
        // not the unit's CURRENT hex when a move-and-attack applies.
        const std::vector<int>& occupants = model_.state.unitsAt(toHexId);
        const bool enemyTarget =
            !occupants.empty() && model_.state.units[size_t(occupants[0])].side != model_.state.currentSide;
        std::optional<int> approach;
        if (enemyTarget && !sel.fired && sel.supply > 0 && !withinWeaponReach(sel.hexId, toHexId, range))
            approach = selectApproachHex(unitIdx, toHexId, range);
        const int fromHexId = approach.value_or(sel.hexId);

        const ChargePlan plan = planCharge(model_.state, unitIdx, toHexId, fromHexId, unitTypes_, weapons_, terrFx_,
                                           transFx_, tileInfo_, model_.set.map);

        if (aiWantsCharge) {
            // Stage 11 Task 6: the AI never opens a modal or shows a notice
            // (same gating pattern ai_turn_driver.cpp/resolveOrDeferStackChoice
            // already use elsewhere) -- `planCharge` still runs the SAME gate
            // `00464a70` runs for a human attempt (this port has no separate
            // `param_4=0` "AI early-checks-only" shape; the pin's own "AI
            // verdict" section only disclosed `ai_DrlShouldCharge`'s OWN
            // predicate as AI-specific, not a second copy of the affordability
            // gate). A refusal here just falls through to an ordinary
            // (non-charge) attack -- `combat_DrlCanWeAttack`'s own
            // `00491260:74-76` "a nonzero gate return clears the flag" reading
            // -- rather than ever being presented.
            if (plan.refusal != ChargeRefusal::kNone) {
                return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/false, /*chargeRolls=*/0);
            }
            if (!plan.needsConfirm) {
                // Free charge -- same "issue at once" reading the human path
                // uses just below.
                return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/true, /*chargeRolls=*/0);
            }
            // Auto-answer (orders.md's own "Auto-answer verdict" pin,
            // `FUN_00477660` case `0x70`): `plan.cost < moralePool[0] >> 2` --
            // the CONFEDERATE slot, hardcoded, read even for a Union
            // attacker (the original's own genuine quirk -- `DAT_004fd4cc`'s
            // own staleness is NOT replicated here, per the pin's own
            // explicit instruction: this port reads the CURRENT charge's own
            // just-computed cost, not a stale cross-order global this port
            // has no equivalent of).
            const bool autoYes = plan.cost < (model_.state.moralePool[0] >> 2);
            if (autoYes) {
                return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/true, plan.rollsUsed);
            }
            return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/false, /*chargeRolls=*/0);
        }

        // Refusals present as a NOTICE (BattleScreen's own click dispatch
        // checks consumeChargeRefusalNotice() before presentAttackResult),
        // NOT the ordinary out-of-range attack rejection's modal --
        // mirroring handleManualRallyClick's own refusal presentation, this
        // struct's own citation on why the text can't travel inside an
        // AttackResult a caller would otherwise hand straight to
        // presentAttackResult.
        switch (plan.refusal) {
            case ChargeRefusal::kLosingHeart:
                chargeRefusalNotice_ = kChargeLosingHeartText;
                return {};
            case ChargeRefusal::kInsufficientMorale:
                // string 36 carries no %d's (orders.h's own citation) --
                // cost/pool are populated on `plan` for a future caller that
                // wants them, but the text itself is verbatim, not formatted.
                chargeRefusalNotice_ = kChargeInsufficientMoraleText;
                return {};
            case ChargeRefusal::kNotEnoughSupply:
                chargeRefusalNotice_ = kChargeNotEnoughSupplyText;
                return {};
            case ChargeRefusal::kNone:
                break;
        }
        if (!plan.needsConfirm) {
            // Free charge (an > threshold at roll 0): issue AT ONCE, no modal
            // -- combat_DrlCheckAttackMoraleAffordable's own "an>threshold"
            // return still leaves the affordability flag SET, but this
            // port's own resolveAttack reads needsConfirm==false as exactly
            // that: proceed as a charge, no pool debit request (rollsUsed=0).
            return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/true, /*chargeRolls=*/0);
        }
        // Needs a human confirm -- unreachable for an AI attacker (the
        // `aiWantsCharge` branch above already returned before this point):
        // `wasArmed` can never be true for an AI-controlled side to begin
        // with (armCharge() only ever sets chargeArmed_ via BattleScreen's
        // own human panel-click dispatch, gated !aiTurn there), so reaching
        // HERE means a human attacker armed the charge.
        pendingChargeAttack_ = PendingChargeAttack{unitIdx, toHexId, choice, plan};
        return {};  // synthetic placeholder -- caller checks pendingChargeAttack() first
    }

    return issueAttackOrderExecute(unitIdx, toHexId, choice, /*charge=*/false, /*chargeRolls=*/0);
}

AttackResult BattleScreenInput::issueAttackOrderExecute(int unitIdx, int toHexId, StackTargetChoice choice,
                                                        bool charge, int chargeRolls) {
    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];
    // MOVE-AND-ATTACK in one click (Stage 6 playtest pass 5 item 2,
    // input_HandleAttackClick 00416c10:103-153). When the target is NOT within
    // weapon reach of the unit's CURRENT hex but the unit can MOVE to a firing
    // position and attack this turn, the original's single attack click does BOTH:
    // after combat_DrlCanWeAttack passes (iVar3==0, :102) it MOVES the unit to the
    // approach hex (:103-127), auto-reforms (:128-153), then submits the attack
    // (:154+) -- the whole thing budgeted against MP by FUN_00491760. Orchestrated
    // here in the INPUT layer, composing the existing rules calls (executeMove via
    // issueMoveOrder, then resolveAttack) exactly as the original's handler composes
    // input_BuildMoveCommand + input_BuildAttackCommand -- so rules::resolveAttack
    // stays pure (no move buried inside it). Gated to the case that actually needs
    // it: an enemy target out of current reach, with the whole-set attack gates open
    // (moving can't rescue a unit that has already fired or is out of supply -- those
    // fall straight through to resolveAttack's canonical rejection below).
    const int range = weaponIntCol(sel, weapons_, "Range", 0);
    const std::vector<int>& occupants = model_.state.unitsAt(toHexId);
    const bool enemyTarget =
        !occupants.empty() && model_.state.units[size_t(occupants[0])].side != model_.state.currentSide;
    // Move-and-attack is Range<=1 only (Stage 7 Task 9 Wave 2, owner bug #6):
    // combat_DrlCanWeAttack (Range<=1) computes a real move-up path before
    // firing; FUN_00490430 (Range>1, true long-range/artillery) has no
    // movement step at all -- see recomputeMoveRange's own citation for the
    // full RE trail. A Range>1 unit out of current reach just falls through
    // to the direct resolveAttack call below, which correctly rejects it.
    if (range <= 1 && enemyTarget && !sel.fired && sel.supply > 0 && !withinWeaponReach(sel.hexId, toHexId, range)) {
        if (const std::optional<int> approach = selectApproachHex(unitIdx, toHexId, range)) {
            // issueMoveOrder charges the move MP, clears dug-in, starts the walk
            // animation (moveAnim_), and pushes the move onto undo_.
            const OrderResult moved = issueMoveOrder(*approach);
            if (moved.ok) {
                const AttackResult atk = finalizeAttack(unitIdx, toHexId, choice, charge, chargeRolls);
                if (!atk.ok) {
                    // The reform/attack was unaffordable from the approach hex.
                    // 00416c10 budgets move+form+attack TOGETHER and only commits
                    // the move once the whole thing fits; this port commits the move
                    // then rolls it back on an unaffordable attack, leaving the click
                    // a true no-op (the "no state change" the pass-5 brief requires).
                    // resolveAttack rejects BEFORE it clears undo_ (canAttackHex /
                    // prepareAttackFormation run first, combat.cpp), so the move's
                    // undo entry is still on the stack to pop. finalizeAttack already
                    // set the rejection hint.
                    undo_.undoLast(model_.state);
                    moveAnim_.reset();
                    hud_.setUndoEnabled(!undo_.empty());
                    recomputeMoveRange();
                }
                return atk;
            }
        }
    }

    // Direct attack (already in reach) OR no reachable firing position: resolve /
    // reject from the current hex (finalizeAttack sets the rejection hint itself).
    return finalizeAttack(unitIdx, toHexId, choice, charge, chargeRolls);
}

std::optional<AttackResult> BattleScreenInput::handleMapLeftClick(int x, int y) {
    if (!camera_) return std::nullopt;
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    if (!hex || hex->col < 0 || hex->row < 0) return std::nullopt;
    const int hexId = hex->col * 100 + hex->row;

    // Left-click gesture grammar (owner's playtest rule, Stage 6 BUG 3b +
    // pass 4):
    //  - enemy-occupied hex   -> ATTACK (issueAttackOrder);
    //  - FRIENDLY-occupied hex -> MOVE iff it's a legal move destination for
    //    the selected unit (a legal 2-unit STACK), else INERT;
    //  - empty hex -> MOVE (issueMoveOrder).
    const std::vector<int>& occupants = model_.state.unitsAt(hexId);
    if (!occupants.empty()) {
        if (model_.state.units[size_t(occupants[0])].side != model_.state.currentSide)
            return issueAttackOrder(hexId);
        // FRIENDLY-occupied hex. Pass 4 (owner's rule): route to a MOVE when
        // it's a legal move destination -- a legal 2-unit STACK. orders.md §3's
        // pinned stacking gate is an occupancy CAP OF 2, class-agnostic:
        // state_MoveStepLegalCost (0045e900) returns 99999 (blocked) only once a
        // hex already holds 2 units (unless enemy-occupied), with NO class-pair
        // constraint -- so a hex holding ONE friendly unit is a legal stack
        // destination, and the owner's stated arty+non-arty pairs are a subset
        // of that cap. Delegate the legality to moveRange_ (the cached
        // legalMoves result, which already applies that same gate via
        // rules::stepCost) rather than re-deriving stacking in the input layer;
        // a friendly hex NOT in range stays INERT (the pass-3 guarantee: no
        // confusing "No path" rejection hint, and right-click remains the
        // select gesture). The selected unit's OWN hex sits in moveRange_ at
        // cost 0 but is never a move (a self-stack) -- excluded via hexId !=
        // selHex.
        if (model_.selectedUnit) {
            const int selHex = model_.state.units[size_t(*model_.selectedUnit)].hexId;
            const std::unordered_map<int, int>* range = moveRangePtr();
            if (hexId != selHex && range && range->count(hexId)) issueMoveOrder(hexId);
        }
        return std::nullopt;
    }

    issueMoveOrder(hexId);
    return std::nullopt;
}

std::string BattleScreenInput::mapHint(int x, int y) const {
    if (!camera_) return "";
    const std::optional<HexRef> hex = pixelToHex(*camera_, x, y);
    if (!hex || hex->col < 0 || hex->row < 0) return "";

    const std::vector<int>& occupants = model_.state.unitsAt(hex->col * 100 + hex->row);
    if (occupants.empty()) {
        // battlefield.md only captured "LC - Move..." with a FRIENDLY unit
        // currently selected; open ground with nothing (or an enemy)
        // selected has no captured string, so it stays blank. "Friendly"
        // means model_.state.currentSide (Stage 6 Task 7: orders can only
        // be issued for the side whose half is live, not the human's
        // originally-picked army -- same currentSide fix as
        // BattleScreen::centerCameraOnFirstPlayerUnit's own citation).
        if (model_.selectedUnit) {
            const BattleUnit& sel = model_.state.units[size_t(*model_.selectedUnit)];
            if (sel.side == model_.state.currentSide) return "LC - Move selected unit to this location";
        }
        return "";
    }

    // A hex's occupants are always the same side (opposing units can't share
    // a hex in this game) -- the first occupant's side speaks for the stack.
    if (model_.state.units[size_t(occupants[0])].side != model_.state.currentSide)
        return "LC Attack unit, RC Select unit";
    if (occupants.size() > 1) return "LC for Data, RC Select stacked unit";
    return "";  // own single, unstacked unit: no verbatim hint was captured
}

}  // namespace cwg2
