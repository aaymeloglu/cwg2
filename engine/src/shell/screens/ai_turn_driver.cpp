#include "shell/screens/ai_turn_driver.h"

#include <climits>
#include <iostream>
#include <vector>

#include "rules/combat.h"    // hexDistance; unitClassOf (combat_basics.h)
#include "rules/movement.h"  // hexNeighbors
#include "rules/orders.h"    // terrainAllowsDigIn

namespace cwg2 {

namespace {

// [Quality fold ledger item 8]: nullptr on an out-of-range OR already-dead
// (men<=0, "died earlier this half") unit -- the combined bounds+liveness
// guard `dispatchOrder`/`dispatchMoveOrAttack`/`tryAdjacentAttack`/
// `tryRelocate`/`resolveMoveAdjacentTarget`/`hexHasLiveEnemy` all repeated
// verbatim before Task 15.
const BattleUnit* liveUnit(const BattleState& state, int idx) {
    if (idx < 0 || size_t(idx) >= state.units.size()) return nullptr;
    const BattleUnit& u = state.units[size_t(idx)];
    return u.men > 0 ? &u : nullptr;
}

// True if `hexId` currently holds a LIVE unit on the opposing side of
// `mySide` -- the "is this order's targetHex actually an attack?" gate every
// dispatch branch below needs before deciding whether to call devIssueAttack
// or devIssueMove.
// #103: the original's per-order switch selects the unit at 4773b1, and the selection's panel draw stores a
// refreshed stat9, before the case's MP check and target-range returns, for cases 3/4/5/6/7/9/0xa/0x46/0x47/
// 0x48/0x4a/0x4c; 8 and 0x49 do not select there. So a no-op order of those cases still stores.
bool selectsBeforeChecks(int action) {
    switch (action) {
        case 3: case 4: case 5: case 6: case 7: case 9: case 0xa:
        case 0x46: case 0x47: case 0x48: case 0x4a: case 0x4c:
            return true;
        default:
            return false;
    }
}

// ai_DrlExecuteOrder 00475b00 sends actions 6/7/9/0xa (475b6f..475ba0), and action 3 for type classes
// 2/3/4/5/6/0xb/0xc (475ba6..475bce), to ai_DrlRedirectOrder 00436230, whose routed rewrite (436274) comes
// before any selectable test. The port's kAttackNearbyTarget (6) and kMoveToScoredHex (9) carry the
// original's own action numbers.
bool redirectsBeforeSelectable(int action, int unitClass) {
    switch (action) {
        case 6: case 7: case 9: case 0xa:
            return true;
        case 3:
            switch (unitClass) {
                case 2: case 3: case 4: case 5: case 6: case 0xb: case 0xc:
                    return true;
                default:
                    return false;
            }
        default:
            return false;
    }
}

bool hexHasLiveEnemy(const BattleState& state, int hexId, int mySide) {
    if (hexId < 0) return false;
    for (int idx : state.unitsAt(hexId)) {
        const BattleUnit* u = liveUnit(state, idx);
        if (u && u->side != mySide) return true;
    }
    return false;
}

}  // namespace

std::optional<int> nearestHexInRange(const std::unordered_map<int, int>& range, int toHex, int minDist,
                                     int maxDist, int tieHex) {
    int best = -1, bestDist = INT_MAX, bestTie = INT_MAX;
    for (const auto& [hex, cost] : range) {
        (void)cost;
        const int d = hexDistance(hex, toHex);
        if (d < minDist || d > maxDist) continue;
        const int t = hexDistance(hex, tieHex);
        if (d < bestDist || (d == bestDist && (t < bestTie || (t == bestTie && hex < best)))) {
            bestDist = d;
            bestTie = t;
            best = hex;
        }
    }
    return best >= 0 ? std::optional<int>(best) : std::nullopt;
}

bool AiTurnDriver::tick(AppContext& ctx) {
    // Mid-half pause: an attack-result modal (retreat notice/leader-death
    // confirm/casualty table) is a REAL blocking window even during the AI's
    // own turn (gameplay.md's live capture: "every casualty report is a
    // modal the human must click through mid-enemy-turn"; FUN_00483e50's own
    // audience-class dispatch confirms classes 1/2 force a real window while
    // g_AiAutoPlay is set) -- this header's own "MODALS (FIX ROUND)" section.
    // Only checked once a half is actually IN PROGRESS (currentPlan_ set,
    // not yet ended): planHalf() below handles the OTHER, silently-answered
    // modal (the incoming handover) on its own terms, before this check ever
    // needs to apply.
    if (currentPlan_ && !halfEnded_ && screen_.turnModalOpen()) return true;

    if (!currentPlan_ || halfEnded_) {
        halfEnded_ = false;
        currentPlan_.reset();
        orderIndex_ = 0;
        ordersProcessed_ = 0;
        capped_ = false;
        planHalf(ctx);
        // Defensive, not expected: planHalf() itself never opens a modal
        // (str-656 is never shown by this port at all -- this header's own
        // "str-656 (NEVER SHOWN)" citation). dismissIncomingHandoverModal()'s
        // own bounded guard (32 Enters) could in principle still leave
        // something open if a widget were
        // genuinely stuck; pausing here rather than dispatching orders into
        // a modal-owned input state costs nothing in the expected case.
        if (screen_.turnModalOpen()) return true;
    }

    if (orderIndex_ >= currentPlan_->orders.size()) {
        // Defensive: planAiTurn always appends a terminator (ai.md "Half-turn
        // pacing"), so this should be unreachable outside setPlanForTest
        // misuse -- never spin, just close the half out the same way.
        endHalf(ctx);
        return false;
    }

    ++ordersProcessed_;
    if (ordersProcessed_ > kMaxAiOrders) {
        std::cerr << "AiTurnDriver: hit MAX_AI_ORDERS (" << kMaxAiOrders
                  << ") for side " << screen_.model().state.currentSide
                  << " -- force-ending half [RE ai.md: 'a defensive queue-size"
                     " cap in the port's own driver loop is REQUIRED']\n";
        capped_ = true;
        endHalf(ctx);
        return false;
    }

    const AiOrder order = currentPlan_->orders[orderIndex_++];
    // str-664 "Opponent Issuing Orders" -- ai_turn_driver.h's own
    // "MESSAGE-BAR AI STATUS" citation (ai_DrlProcessTurn 00475740:12):
    // unconditional before EVERY dispatched order, including the terminator
    // -- the original's own call site has no type-based gate either.
    screen_.devSetAiStatusHint("Opponent Issuing Orders");
    dispatchOrder(ctx, order);
    return !halfEnded_;
}

int AiTurnDriver::runFullHalf(AppContext& ctx) {
    int ticks = 0;
    bool more = true;
    while (more) {
        more = tick(ctx);
        ++ticks;
    }
    return ticks;
}

void AiTurnDriver::planHalf(AppContext& ctx) {
    // The handover/arrival modal the PRECEDING transition just opened for
    // this side is SILENTLY auto-answered (gameplay.md's own live capture:
    // "NO 'Union Commander: Prepare to issue orders.' modal appears in AI
    // mode") -- this header's own "MODALS (FIX ROUND)" section. This is the
    // ONLY call site for this dismissal; attack-result modals mid-half do
    // NOT get this treatment (tick()'s own pause check handles those).
    dismissIncomingHandoverModal(ctx);
    // "Undo must not span the AI half" -- cleared at half-START (see this
    // header's own "UNDO" citation for the half-END clear too).
    screen_.devClearUndo();

    // str-662 "Opponent Planning Strategy" -- this header's own
    // "MESSAGE-BAR AI STATUS" citation (ai_DrlSetupTurnOrders 004a6e70:18):
    // non-blocking message-bar text, NOT a modal. str-656 is deliberately
    // NOT queued anywhere in this function (or anywhere else in this port)
    // -- see this header's own "str-656 (NEVER SHOWN)" section.
    screen_.devSetAiStatusHint("Opponent Planning Strategy");

    const BattleState& state = screen_.model().state;
    const int side = state.currentSide;
    const AiPlan* prev = previousPlan_[size_t(side)] ? &*previousPlan_[size_t(side)] : nullptr;
    // Wave 8 Task H fix round: the REAL AiMapContext the constructor was
    // given, not the all-null default -- see the constructor's own citation
    // on why that default silently killed every scored arm in production.
    currentPlan_ =
        planAiTurn(state, roster_, unitTypes_, weapons_, prefs_, totalTurns_, chanceRng_, prev, mapCtx_);
    orderIndex_ = 0;
}

void AiTurnDriver::endHalf(AppContext& ctx) {
    // Capture BEFORE devFinishEndTurn flips currentSide -- the plan just
    // executed belongs to the side whose half is ENDING, not whichever side
    // is current once this returns (ai_planner.h's own per-side `previous`
    // cross-turn persistence seam).
    const int side = screen_.model().state.currentSide;
    if (currentPlan_) previousPlan_[size_t(side)] = *currentPlan_;

    // Bulk-resupply "resolves silently" (ai.md) -- apply the SAME
    // endTurnBulkResupply effect a human's confirmed bulk modal would, with
    // no widget ever shown.
    screen_.devApplyBulkResupply(ctx, SupplyTier::kFull);
    // See this header's own "UNDO" citation: cleared again here so none of
    // this half's own AI-authored move/attack undo entries survive into the
    // human's next intervening turn.
    screen_.devClearUndo();
    // ai_turn_driver.h's own "MESSAGE-BAR AI STATUS" citation: the human's
    // own next half must not inherit stale "Opponent Issuing Orders"/"Enemy
    // Troops Moving" text -- cleared here, right before control actually
    // passes, rather than left to whichever mouse move the human happens to
    // make first over the map.
    screen_.devSetAiStatusHint("");
    screen_.devFinishEndTurn(ctx);
    halfEnded_ = true;
}

void AiTurnDriver::dispatchOrder(AppContext& ctx, const AiOrder& order) {
    if (order.action == AiAction::kTerminator) {
        endHalf(ctx);
        return;
    }

    const BattleState& state = screen_.model().state;
    const BattleUnit* unit = liveUnit(state, order.unitNum);
    if (!unit) return;

    // An order for a unit routed when it runs becomes order 0x47 (#116, #302): both gates sit ahead of every
    // move, attack, rest and dig-in, and only the 0x49 terminator gets past them. The orders that go through
    // ai_DrlRedirectOrder are rewritten first thing there (436274). Every other order is rewritten at 475c36,
    // after the selectable test at 475bf2, which turns it into action 1 (nothing, not even a select) when it
    // fails. The funnel's case 0x47 then selects the unit (47727c) and clicks its Rally (0047b6f0 ->
    // 00417d20), with the computer's answers (BattleScreen::aiRally).
    if (isRouted(*unit)) {
        if (unit->side != state.currentSide) return;  // 00476e60's prologue, either path
        if (!redirectsBeforeSelectable(order.action, unitClassOf(*unit, unitTypes_)) &&
            !screen_.aiUnitSelectable(order.unitNum))
            return;  // 475c10: action 1
        if (screen_.aiSelectUnit(order.unitNum)) screen_.aiRally(ctx, order.unitNum);
        return;
    }

    switch (order.action) {
        case AiAction::kNoop:
            return;  // confirmed no-op in both original switches [RE ai.md]
        case AiAction::kDigIn:
            dispatchDigIn(ctx, order);
            return;
        case AiAction::kRest:
            dispatchRest(ctx, order);
            return;
        case AiAction::kMoveToCombatLine: {
            // Task 14's own remit: recompute the REAL staging hex from
            // groupIndex (the planner's own targetHex here is the explicitly
            // "irrelevant" kAiCombatLineSentinelHex) -- this port's stand-in
            // for ai_DrlBuildCombatLine is the group's own objectiveHex
            // (already this port's own approximation of the combat-line
            // target for Attack-postured groups, ai_planner.cpp's own
            // computeObjectiveHex citation).
            int target = order.targetHex;
            if (order.groupIndex >= 0 && size_t(order.groupIndex) < currentPlan_->groups.size())
                target = currentPlan_->groups[size_t(order.groupIndex)].objectiveHex;
            dispatchMoveOrAttack(ctx, order, target);
            return;
        }
        case AiAction::kAttack:
        case AiAction::kAttackVariant:
        case AiAction::kAttackAtScoredHex:
        // Wave 8 Task H: kMoveToScoredHex (cases 8/10/0xb-else's real
        // best-scored-hex targeting) / kAttackNearbyTarget (case 6/0xc's
        // nearest-unused-enemy targeting) -- both carry a REAL, already-
        // resolved per-unit `targetHex` from the planner's own scorers
        // (unlike kMoveToCombatLine above, which deliberately overrides
        // `targetHex` from `groupIndex` instead), so they dispatch exactly
        // like kAttack/kAttackVariant/kAttackAtScoredHex: trust the order's
        // own target verbatim.
        case AiAction::kMoveToScoredHex:
        case AiAction::kAttackNearbyTarget: {
            const bool selected = selectsBeforeChecks(order.action) && screen_.aiSelectUnit(order.unitNum);
            dispatchMoveOrAttack(ctx, order, order.targetHex, selected);
            return;
        }
        case AiAction::kMoveAdjacent: {
            if (!screen_.aiSelectUnit(order.unitNum)) return;  // 4773b1, before the target check
            const int target = resolveMoveAdjacentTarget(order.unitNum, order.targetHex);
            if (target < 0) return;  // already at the target -- no-op [RE ai.md 0x4c]
            dispatchMoveOrAttack(ctx, order, target, /*selected=*/true);
            return;
        }
        default:
            // Reachable only if a future pass opens the escalations that
            // produce order 9/10/0xe and starts emitting bare 6/7/9 action
            // codes (ai_planner.cpp's own citation: today's assignGroupOrders
            // /assignDefensiveGroupOrder reduced scope never does) -- those
            // would need the full ai_DrlRedirectOrder type-keyed tree this
            // driver deliberately doesn't port (this file's own "DISPATCH
            // MAP" citation). Loud, not silent, so that gap surfaces instead
            // of quietly dropping orders (cap-hit diagnostic's own pattern).
            std::cerr << "AiTurnDriver: unrecognized order action 0x" << std::hex << order.action
                      << std::dec << " for unit " << order.unitNum
                      << " -- dropped (planner never emits 6/7/9/10 today; port the redirect tree"
                         " if this fires) [RE ai.md]\n";
            return;
    }
}

void AiTurnDriver::dispatchDigIn(AppContext& ctx, const AiOrder& order) {
    if (!screen_.aiSelectUnit(order.unitNum)) return;
    issueDigInOrder(ctx, order.unitNum);
}

void AiTurnDriver::issueDigInOrder(AppContext& ctx, int unitIdx) {
    const BattleUnit* unit = liveUnit(screen_.model().state, unitIdx);
    if (!unit) return;
    if (unit->dugIn) {  // 00475b00 case 4, dugInFlags != 0: re-traced as action 5
        screen_.devIssueRest(ctx, SupplyTier::kFull);
        return;
    }
    if (screen_.devIssueDigIn().ok) return;
    // 004bbf30 -> 'D' with works flag 1 is #87's. It cannot pass here: 004bb9d0 returns 004bbf30's result for
    // class 2, and 004bbf30 refuses every other class.
    const bool otherFormationDigs =
        mapCtx_.map && mapCtx_.tileInfo && mapCtx_.terrFx && mapCtx_.transFx &&
        terrainAllowsDigIn(*unit, unit->formation == 1 ? 0 : 1, unitTypes_, *mapCtx_.map, *mapCtx_.tileInfo,
                           *mapCtx_.terrFx, *mapCtx_.transFx);  // 47702e..47709b
    // checkFormationToggle inside carries UNITTYPE +0x4c (476fff) and 0045d9c0's MP and cost tests (4770a5),
    // and 0045db30's routed refusal (+0xac == 2, #306); dispatchOrder's routed gate has already turned a
    // routed unit's order into its Rally (order 0x47).
    if (otherFormationDigs && screen_.devIssueFormationToggle().ok) return;
    screen_.devIssueRest(ctx, SupplyTier::kFull);
}

void AiTurnDriver::dispatchRest(AppContext& ctx, const AiOrder& order) {
    if (!screen_.aiSelectUnit(order.unitNum)) return;
    // SupplyTier::kFull [RE ai.md: "note the 0x411 literal argument... sits
    // in the 0x410-0x414 resupply-tier constant family... consistent with
    // this arm's Rest labeling" -- 0x411 == kFull].
    screen_.devIssueRest(ctx, SupplyTier::kFull);
    // No follow-up analog is pinned for a rejected Rest (ai.md's g_AiOrderResult
    // table only covers Dig-In/Attack rejections) -- a rejection is simply
    // dropped, matching "never invents behavior" for an unpinned path.
}

void AiTurnDriver::dispatchMoveOrAttack(AppContext& ctx, const AiOrder& order, int targetHex, bool selected) {
    const int unitIdx = order.unitNum;
    const BattleState& state = screen_.model().state;
    const BattleUnit* unit = liveUnit(state, unitIdx);
    if (!unit) return;
    if (targetHex < 0 || targetHex == unit->hexId) return;  // no real target, or already there

    if (!selected && !screen_.aiSelectUnit(unitIdx)) return;

    if (hexHasLiveEnemy(state, targetHex, unit->side)) {
        // Wave 8 Task R pre-filter: skip a doomed attack instead of issuing
        // it and getting rejected. devAttackRangePtr() -- the SAME
        // move-and-attack-AWARE attackable-enemy-hex set the map's own
        // shading overlay computes (recomputeMoveRange's citation,
        // battle_screen_input.cpp: shared planAttack for fully feasible
        // Range<=1 approaches, current-position-only for Range>1) -- is the right
        // predicate here, NOT a bare current-hex/current-MP
        // attackEligibilityFrom probe: this driver's own devIssueAttack call
        // below composes issueAttackOrderWithChoice's move-and-attack path
        // (battle_screen_attack.cpp, also using planAttack) for melee orders
        // whose target is out of CURRENT reach but reachable by moving first -- a naive
        // current-position-only probe would reject those before ever
        // trying, wrongly, which a fix-round regression tooth caught
        // (ai_battle_e2e_test.cpp's own Wave 7 Task K test: an AI group
        // closing distance on a stationary enemy stopped landing its attack
        // once genuinely adjacent-by-move, because the naive probe judged
        // "not eligible from here" every single order despite the unit
        // having ample MP to close and fire in one composed click, exactly
        // as issueAttackOrderWithChoice allows a human to). This is
        // belt-and-suspenders with presentAttackResult/finalizeAttack's own
        // AI-controlled suppression (battle_screen.cpp/
        // battle_screen_input.cpp) -- that gate alone would keep a rejection
        // silent, but a doomed melee attack that needs a reform first would
        // still PARTIALLY COMMIT (prepareAttackFormation flips formation and
        // charges MP before the later Attack-MP-cost gate rejects it --
        // resolveAttack's own "not rolled back" citation, combat.cpp) if
        // actually attempted; skipping the attempt entirely keeps the
        // unit's state genuinely untouched, not merely silent.
        // resolveAttack's own rejection stays the fallback safety net below,
        // unchanged, for the cases this predicate and resolveAttack could
        // still disagree on -- this is a pre-filter, not a replacement.
        const auto* attackable = screen_.devAttackRangePtr();
        if (attackable && attackable->count(targetHex)) {
            // No auto-dismiss here (fix round -- this header's own "MODALS
            // (FIX ROUND)" citation): whatever presentAttackResult just
            // opened (result table, or -- an eligibility/resolveAttack
            // disagreement -- the plain rejection modal, now suppressed for
            // AI anyway) is a genuine attack-result modal and stays open;
            // tick()'s own pause check stops the driver from doing anything
            // further until the human dismisses it. If it WAS a rejection
            // (r.ok false), the fallback attempts below still run in this
            // SAME tick (ai.md's own follow-up semantics are inline retries
            // within one executor pass, not separate ticks) -- each one's
            // own presentAttackResult call simply REPLACES whatever modal
            // the previous attempt queued (openNextModal always overwrites
            // turnModal_), so only the LAST attempt's outcome is what the
            // human actually sees and must dismiss.
            const AttackResult r = screen_.devIssueAttack(ctx, targetHex / 100, targetHex % 100);
            if (r.ok) return;
        }
        if (tryAdjacentAttack(ctx, unitIdx, targetHex)) return;
        if (tryRelocate(ctx, unitIdx, targetHex)) return;
        if (screen_.aiSelectUnit(unitIdx)) issueDigInOrder(ctx, unitIdx);
        return;
    }

    // Not an attack target -- move toward it (the "shared move/attack tail"'s
    // OTHER half, ai.md's own "walk toward the target" framing).
    if (issueMove(targetHex / 100, targetHex % 100).ok) return;
    if (const std::optional<int> step = closestReachableHexToward(targetHex, unit->hexId))
        if (issueMove(*step / 100, *step % 100).ok) return;
    if (screen_.aiSelectUnit(unitIdx)) issueDigInOrder(ctx, unitIdx);
}

bool AiTurnDriver::tryAdjacentAttack(AppContext& ctx, int unitIdx, int targetHex) {
    const BattleState& state = screen_.model().state;
    const BattleUnit* unit = liveUnit(state, unitIdx);
    if (!unit) return false;
    const int side = unit->side;
    const int col = targetHex / 100, row = targetHex % 100;
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {
        if (nc < 0 || nr < 0) continue;
        const int hex = nc * 100 + nr;
        if (hex == targetHex) continue;
        if (!hexHasLiveEnemy(state, hex, side)) continue;
        if (!screen_.aiSelectUnit(unitIdx)) continue;
        // Wave 8 Task R pre-filter -- same devAttackRangePtr() predicate,
        // same rationale as dispatchMoveOrAttack's own citation just above:
        // skip a neighbor this move-and-attack-aware set already knows is
        // unreachable this turn rather than attempting it.
        const auto* attackable = screen_.devAttackRangePtr();
        if (!attackable || !attackable->count(hex)) continue;
        // No auto-dismiss here either -- see dispatchMoveOrAttack's own
        // citation just above; this attempt's own modal (or its overwrite of
        // a prior failed attempt's modal) is left for the human.
        const AttackResult r = screen_.devIssueAttack(ctx, nc, nr);
        if (r.ok) return true;
    }
    return false;
}

bool AiTurnDriver::tryRelocate(AppContext& ctx, int unitIdx, int targetHex) {
    (void)ctx;
    const BattleState& state = screen_.model().state;
    const BattleUnit* unit = liveUnit(state, unitIdx);
    if (!unit) return false;
    const int fromHex = unit->hexId;
    if (!screen_.aiSelectUnit(unitIdx)) return false;
    const auto* range = screen_.devMoveRangePtr();
    if (!range) return false;

    // A port stand-in with no live counterpart: on this path the original walks toward the target through
    // 00498000 or queues a Dig-In (00476e60 case 3, 00476e60.c:296-357; #230), and the executor's 0x75
    // relocation (004780d0) is dead (ai.md 0x75 row). Moves to the nearest reachable hex 1 or 2 hexes out;
    // ties to the one nearest the order's target, then the lowest hex id (nearestHexInRange, #267).
    const std::optional<int> best = nearestHexInRange(*range, fromHex, 1, 2, targetHex);
    return best && issueMove(*best / 100, *best % 100).ok;
}

OrderResult AiTurnDriver::issueMove(int col, int row) {
    // str-663 pin (ai_turn_driver.h's own "MESSAGE-BAR AI STATUS" citation):
    // set unconditionally at entry, matching input_ApplyMoveCommand's own
    // unconditional-before-execution write -- not gated on the move actually
    // succeeding (see that citation's own note on the resulting cosmetic
    // edge case).
    screen_.devSetAiStatusHint("Enemy Troops Moving");
    return screen_.devIssueMove(col, row);
}

int AiTurnDriver::resolveMoveAdjacentTarget(int unitIdx, int targetHex) const {
    const BattleState& state = screen_.model().state;
    const BattleUnit* unit = liveUnit(state, unitIdx);
    if (!unit) return targetHex;
    const int fromHex = unit->hexId;
    if (fromHex == targetHex) return -1;  // already at the target -- no-op [RE ai.md 0x4c]

    // Candidates: the target itself + its 6 neighbors [RE ai.md: "tries 5
    // candidate hexes around the (blocked) target"].
    std::vector<int> candidates = {targetHex};
    const int col = targetHex / 100, row = targetHex % 100;
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {
        if (nc < 0 || nr < 0) continue;
        candidates.push_back(nc * 100 + nr);
    }
    int best = -1, bestDist = INT_MAX;
    for (int hex : candidates) {
        // "free" approximation: under the 2-unit stacking cap. CHECKED, not
        // extended (Stage 7 Wave 5 Task S, same reasoning as ai_planner.cpp's
        // bestAdjacentAttackHex): this candidate-scoring pre-filter doesn't
        // model the new stack-pair gate either, but the real move this picks
        // still executes via devIssueMove -> executeMove -> stepCost, which
        // re-applies the full gate -- no bypass.
        if (state.unitsAt(hex).size() >= 2) continue;
        const int d = hexDistance(fromHex, hex);
        if (d < bestDist) {
            bestDist = d;
            best = hex;
        }
    }
    return best >= 0 ? best : targetHex;
}

std::optional<int> AiTurnDriver::closestReachableHexToward(int targetHex, int fromHex) const {
    const auto* range = screen_.devMoveRangePtr();
    if (!range) return std::nullopt;
    // Ties to the hex nearest the unit's own, then the lowest hex id (nearestHexInRange, #267).
    return nearestHexInRange(*range, targetHex, 0, INT_MAX, fromHex);
}

void AiTurnDriver::dismissIncomingHandoverModal(AppContext& ctx) {
    // ONLY the incoming half-transition modal (fix round -- this header's
    // own "MODALS (FIX ROUND)" citation: gameplay.md's live capture pins
    // this ONE modal as silently auto-answered when the incoming side is
    // AI-controlled, unlike attack-result modals mid-half). Bounded, not
    // unbounded: a real transition sequence here is at most 3 entries
    // (beginHalfModalSequence's own "up to 3", battle_screen.h's own
    // citation) -- this guard exists so a genuinely stuck widget can never
    // hang the driver, not because a longer sequence is expected.
    int guard = 0;
    while (screen_.turnModalOpen() && guard++ < 32) {
        screen_.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    }
}

}  // namespace cwg2
