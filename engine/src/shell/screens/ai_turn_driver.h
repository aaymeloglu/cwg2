#pragma once

#include <array>
#include <optional>
#include <string>

#include "gamedata/aiprefs.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "rules/ai_planner.h"
#include "rules/rng.h"
#include "shell/screens/battle_screen.h"

namespace cwg2 {

// Stage 7 Task 14: the AI turn driver. Ports ai.md's two nested loops --
// `ai_ProcessTurn`/`ai_DrlProcessTurn`'s ONE-order-per-idle-tick executor
// (`ai.md "Entry points"/"Half-turn pacing"`) sitting on top of Task 13's
// `planAiTurn` (the per-turn planner, `ai_DrlSetupTurnOrders`'s port) -- onto
// this port's OWN order lanes: every dispatched order is executed by calling
// the SAME `BattleScreenInput`/`BattleScreen` methods a human mouse click or
// hotkey reaches (`devIssueMove`/`devIssueAttack`/`devIssueDigIn`/
// `devIssueRest`, all reused verbatim, per the coordinator's house rule --
// "the whole point is the human lanes"), so the AI's half plays out visibly
// through the exact same camera/animation/modal/sound machinery a human
// half does. Task 15 owns the REAL per-half entry split (`BattleModel::
// aiControlled` recomputed from `g_GameType x g_CurrentPhase`, ai.md's own
// "Seat encoding" section) -- this driver only needs `BattleScreen` to exist
// and `model().state.currentSide` to be the side it's driving; the caller
// decides WHEN to call `tick()`/`runFullHalf()`.
//
// ================================ DISPATCH MAP ================================
// ai.md's own executor-arms table (`ai_DrlExecuteOrder`'s switch) + the
// funnel's shared move/attack tail (`ai_DrlProcessOrderMessage`, codes
// 2/3/0x4b/0x4c/0xa sharing ONE submission landing) collapse, for what
// Task 13's own planner actually emits (its own header's "smallest
// approximation" note -- decision-values 6/8/10/0xb-else/0xc all alias to
// case 2's shape), onto a SMALL set of concrete dispatches this driver
// implements directly rather than porting the full 14-callee
// `ai_DrlRedirectOrder` type-keyed tree (ai.md's own "never directly
// executed -- always resolved through this redirect" framing for bare
// 6/7/9/10 -- but Task 13's planner never queues bare 6/7/9 at all, and its
// ONLY 6/7/9/10-family emission, decision-value 9's action=0xa/10, is itself
// currently UNREACHABLE given assignGroupOrders'/assignDefensiveGroupOrder's
// own reduced scope -- ai_planner.cpp's own citation: order values 9/10/0xe
// are never produced. This driver still dispatches 0xa/0x4b/0x4c generically,
// for forward-compatibility with a future pass that opens those escalations,
// but does not build the redirect tree's own unopened per-type target
// selectors -- JUDGED, cited here rather than silently narrowed):
//   - kNoop(1)              -> no-op (confirmed dead in both original switches)
//   - kDigIn(4)             -> devIssueDigIn(); one bounded retry on
//                              rejection (0x71 RETRY analog, ai.md: "non-Drl
//                              dig-in (action 4) only: re-trace... re-issue
//                              action 4 again")
//   - kRest(5)               -> devIssueRest(kFull) (bypasses the modal --
//                              "AI halves never block", ai.md's 0x411-literal
//                              citation for the tier)
//   - kMoveToCombatLine(2)   -> target = the order's OWN group's objectiveHex
//                              (Task 14's own remit per ai.md: the planner's
//                              own targetHex here is an explicitly
//                              "irrelevant... recomputed from groupIndex"
//                              sentinel) -> the shared move/attack tail
//   - kAttack(3)/kAttackVariant(0x4b)/kAttackAtScoredHex(0xa)
//                            -> the shared move/attack tail at order.targetHex
//   - kMoveAdjacent(0x4c)    -> resolveMoveAdjacentTarget (ai.md's own "if
//                              already at target, no-op; else try the target +
//                              its 6 neighbors for a free hex" shape) -> the
//                              shared move/attack tail
//   - kTerminator(0x49)      -> ends the half (see "Half-end" below)
//
// The SHARED MOVE/ATTACK TAIL (dispatchMoveOrAttack): if targetHex holds a
// live enemy, attempt devIssueAttack there; on rejection, two follow-up
// analogs (g_AiOrderResult's sole other pinned values, ai.md "Follow-up
// semantics"):
//   - 0x72 (recompute-adjacent-and-retry): try attacking one of targetHex's
//     6 neighbors instead, if it too holds a live enemy in range. ai.md's own
//     text ("ai_DrlFindAdjacentFreeHex finds an adjacent alternate; re-issue
//     as Attack(3) there") doesn't pin WHICH hex's neighbors ("adjacent to
//     the target" vs "adjacent to the attacker") -- this port reads it as
//     "adjacent to the target", the reading `ai_DrlFindAdjacentFreeHex`'s own
//     name and the 0x4c executor-arm's IDENTICAL "5 candidate hexes around
//     the (blocked) target" shape both support. JUDGED, cited.
//   - 0x75 (abort-and-relocate): ring outward (radius 1, then 2) from the
//     UNIT'S OWN current hex for a reachable (devMoveRangePtr) hex and MOVE
//     there. ai.md's own text says this ALSO "re-issue[s] as Attack(3)
//     there", which this port does NOT replicate literally -- blindly
//     re-attacking from an unverified hex would defeat "abort", and the
//     trigger condition ("unit judged too weak") reads as a genuine
//     retreat/reposition, not a second attack attempt. JUDGED, cited
//     divergence, not a silent narrowing.
// If NEITHER follow-up finds a legal action, the order falls back to
// devIssueDigIn() (ai.md: the funnel's own move-path-failure fallback
// "queues a fresh Dig-In(4) order").
// If targetHex is NOT a live-enemy hex (the move-to-combat-line/move-
// adjacent/no-target cases), the tail instead tries devIssueMove(targetHex)
// directly, then -- on rejection (target outside this turn's move range) --
// the closest REACHABLE hex toward it (devMoveRangePtr's own cached range,
// this port's stand-in for `state_RecomputeMoveRange`/`ExtractMovePath`'s
// "walk toward the target" fallback), then Dig-In as the final fallback.
//
// ================================ HALF-END ================================
// The terminator ends the half: bulk-resupply is applied SILENTLY (
// `devApplyBulkResupply(kFull)`, ai.md's own "AI halves never block on
// modals... silently auto-answered" verdict -- FUN_00483e50's own auto-
// answer dispatcher), undo is cleared a SECOND time (see below), then
// `devFinishEndTurn` -- NOT `endTurn()`, which always opens the bulk-resupply
// PREVIEW modal -- runs the SAME checkBattleEnd + endHalf + handover-modal
// sequence a human's End Turn reaches (the Dawn/Dusk/Night cue, Stage 7 Task
// 10's own pin, lives there and fires for free).
//
// ================================ UNDO ================================
// Cleared at AI-HALF START (the brief's own literal ask, "Undo must not span
// the AI half" -- Stage 6's own barrier-order convention: attack/dig-in/rest
// already clear undo_ on success, enter() clears it at battle start the same
// way) via `devClearUndo()`. This driver ALSO clears it again at AI-HALF END
// (before `devFinishEndTurn`), a judged EXTENSION beyond the letter of that
// instruction: since this driver's own move orders DO go through
// `devIssueMove` (which pushes onto the SAME shared undo_ stack a human's
// move does), leaving those AI-authored entries in place between this half's
// end and the SAME side's next half-start would let the human, on their OWN
// intervening turn, press Undo and roll back the computer's last move -- a
// real behavioral gap the literal "at half-start" placement alone doesn't
// close. Cited here rather than silently added.
//
// ================================ MODALS (FIX ROUND) ================================
// CORRECTED from this file's own first pass, which auto-dismissed every
// modal uniformly. Re-derived directly from `FUN_00483e50`'s own decompiled
// body (`re/export/decomp/00483e50_FUN_00483e50.c`) plus gameplay.md's live
// AI-session capture (lines ~243-251) -- the two sources agree, and the
// capture is unambiguous:
//   - "after OK the UNION (AI) half plays out visibly... every casualty
//     report is a modal the human must click through mid-enemy-turn."
//   - "NO 'Union Commander: Prepare to issue orders.' modal appears in AI
//     mode."
// `FUN_00483e50`'s own audience-class (`param_2`) dispatch confirms WHY both
// halves of that observation hold simultaneously: tracing its nested
// is_ai_game_type/g_AiAutoPlay/param_2 chain by hand shows classes 1 and 2
// force a REAL window even while `g_AiAutoPlay` (the CURRENT side's own
// autoplay flag) is set, while classes 0 and 3 auto-answer silently in that
// same state -- it is NOT a blanket "AI turn = always silent" gate, it's
// PER-MESSAGE. Two distinct policies follow, both implemented below:
//   - **Attack-result modals (mid-half, class 1/2 territory: retreat notice,
//     leader-death confirm, the casualty-report table, combat.md's own
//     citations)**: genuinely BLOCK. `dispatchMoveOrAttack`/
//     `tryAdjacentAttack` no longer auto-dismiss anything they open --
//     `tick()` itself pauses (a pure no-op return) whenever a modal is open
//     mid-half, and only resumes once the human has dismissed it through the
//     ordinary `handleEvent` path (exactly the capture's own "the human must
//     click through mid-enemy-turn").
//   - **The half-transition handover/arrival modal (class 0/3 territory)**:
//     stays SILENTLY auto-answered when the INCOMING side is AI-controlled --
//     `dismissIncomingHandoverModal()` (this file's own renamed, narrowed
//     `drainModals`) still replays the Enter-key dismiss path, but its ONLY
//     call site is the top of `planHalf()`, clearing whatever the PRECEDING
//     transition (`finishEndTurn`'s `beginHalfModalSequence`, or `enter()`'s
//     own turn-1 opener) just queued for THIS side -- never called after an
//     attack. This matches the capture's own "NO ... modal appears in AI
//     mode" finding exactly; it is NOT the same policy as attack-result
//     modals, and should not be unified with them.
//
// ================================ CAP ================================
// `kMaxAiOrders` (MAX_AI_ORDERS, ai.md 0x1450) bounds total order DISPATCHES
// (ticks that actually consume an order, not modal-pause ticks) in ONE half
// -- REQUIRED per ai.md's own Task 14 flag ("termination [of the executor's
// own re-queue tree] rests on the supply gate ALONE... with one unexamined
// potential gap [cavalry formation flips via combat]... a defensive
// queue-size cap in the port's own driver loop is REQUIRED, not merely
// cheap insurance"). Hitting it force-ends the half (same bulk-resupply +
// finishEndTurn tail as a normal terminator) and prints a stderr note;
// `cappedThisHalf()` is the test seam. `dispatchOrder`'s own unrecognized-
// action default is loud the same way (stderr, not a silent no-op) -- see
// its own citation.
//
// ================================ str-656 (FIX ROUND) ================================
// "Enemy troop movements detected! Please wait while we gather
// intelligence." (STRINGTABLE id 656, re/export-resources/string_42.txt).
// Now queued as a REAL `NoticeBox` (`BattleScreen::devQueueNotice`, the SAME
// widget/queue/drain machinery every other modal here uses) at the top of
// every AI half, right after `dismissIncomingHandoverModal` clears whatever
// the incoming transition opened -- per the coordinator's own shipped-modal
// requirement (spec §M3). `lastHalfStartNotice()` still mirrors the text as
// a plain test seam. Placement-at-half-start remains a JUDGED call (ai.md's
// own "bounded dead end": the string's real runtime consumer/trigger site
// was never traced) -- distinguish this from the handover modal's own
// verdict above: str-656's audience class was never pinned either way, so
// this driver takes the coordinator's explicit instruction (a real, human-
// dismissed modal) rather than inferring silence from the unrelated
// handover-modal finding.
class AiTurnDriver {
public:
    // MAX_AI_ORDERS, ai.md line ~41/74 ("assert num_of_ai_orders <=
    // MAX_AI_ORDERS", "0x1450").
    static constexpr int kMaxAiOrders = 0x1450;

    // `screen` is driven headlessly through its own public dev/AI seams --
    // no SDL, no renderer, no fonts required (NoticeBox's own "event handling
    // never depends on layout" contract covers dismissIncomingHandoverModal's
    // handleEvent calls). `roster`/`unitTypes`/`weapons`/`prefs`/`totalTurns` are the
    // SAME gamedata `planAiTurn` itself needs (ai_planner.h's own signature)
    // -- supplied by the caller rather than re-read from `screen`'s own
    // private members, keeping this class's own coupling to BattleScreen
    // limited to its already-public surface (the "keep your surface small"
    // brief). `chanceRng` is the CRT-stream identity (rng.md's stream 2,
    // rng_RandCrt/004df000) `planAiTurn`'s own gates draw from -- NOT
    // `screen`'s own combat `rng_` (a different stream, rng.md's stream 1) --
    // the caller threads whichever Rng real play's own stream-2 identity
    // should be (a fixed seed for deterministic tests, matching rng.h's own
    // FixedRng/StdRng seam).
    AiTurnDriver(BattleScreen& screen, const Roster& roster, const SpreadTable& unitTypes,
                const SpreadTable& weapons, const AiPrefs& prefs, int totalTurns, Rng& chanceRng)
        : screen_(screen),
          roster_(roster),
          unitTypes_(unitTypes),
          weapons_(weapons),
          prefs_(prefs),
          totalTurns_(totalTurns),
          chanceRng_(chanceRng) {}

    // Advances exactly ONE order (ai.md "Half-turn pacing": "ONE order per
    // idle tick"), planning a fresh half first if none is in progress
    // (lazily, on the first tick() after construction OR after the PREVIOUS
    // half ended -- this makes the driver naturally re-callable for every
    // subsequent AI half of the same battle, not just once). PAUSES (a pure
    // no-op, no order consumed) whenever an attack-result modal is open
    // mid-half -- see this header's own "MODALS (FIX ROUND)" section; the
    // human dismisses it through the ordinary handleEvent path, and this
    // driver resumes on a later tick() once it's gone. Returns true if more
    // ticks are needed (including every paused tick); false once this half
    // has ended (via the terminator or the defensive cap) -- the CALL that
    // returns false has already run the full half-end sequence.
    bool tick(AppContext& ctx);

    // Runs tick() until it returns false. NOTE: if an attack-result modal
    // opens mid-half, tick() pauses indefinitely (see its own citation) --
    // nothing in this driver ever dismisses one, so a caller looping this
    // alone will spin forever waiting on a human who never arrives. Only
    // safe to call directly when the half is known not to open one (e.g. a
    // synthetic setPlanForTest() plan with no attacks); real/corpus half
    // runs must drive a modal-dismissal loop around tick() themselves (the
    // test suite's own runFullHalfSimulatingHuman() is the cited pattern).
    // Returns the number of tick() calls made.
    int runFullHalf(AppContext& ctx);

    // ---- Test seams ----
    int ordersProcessedThisHalf() const { return ordersProcessed_; }
    bool cappedThisHalf() const { return capped_; }
    const std::string& lastHalfStartNotice() const { return halfStartNotice_; }
    // Injects a plan directly, bypassing planAiTurn -- the cap/dispatch
    // mutation-teeth tests need to manufacture order sequences (a synthetic
    // runaway past kMaxAiOrders; a hand-picked rejection to exercise one
    // specific follow-up analog) without needing a real board shaped to
    // provoke them. Marks a plan as already "in progress" (tick() won't
    // re-plan until this one ends).
    void setPlanForTest(AiPlan plan) {
        currentPlan_ = std::move(plan);
        orderIndex_ = 0;
        ordersProcessed_ = 0;
        capped_ = false;
        halfEnded_ = false;
    }
    // The per-side plan history (ai_planner.h's own `previous` cross-turn
    // persistence seam) -- readable so a test can confirm a side's SECOND
    // half actually threads its first half's own plan in.
    const std::optional<AiPlan>& previousPlanForTest(int side) const {
        return previousPlan_[size_t(side)];
    }

private:
    void planHalf(AppContext& ctx);
    void endHalf(AppContext& ctx);
    void dispatchOrder(AppContext& ctx, const AiOrder& order);
    void dispatchDigIn(AppContext& ctx, const AiOrder& order);
    void dispatchRest(AppContext& ctx, const AiOrder& order);
    // The shared move/attack tail (see this header's own "DISPATCH MAP").
    void dispatchMoveOrAttack(AppContext& ctx, const AiOrder& order, int targetHex);
    // 0x72 analog: try attacking one of targetHex's own 6 neighbors.
    bool tryAdjacentAttack(AppContext& ctx, int unitIdx, int targetHex);
    // 0x75 analog: ring outward from the unit's own hex for a reachable move.
    bool tryRelocate(AppContext& ctx, int unitIdx);
    // ai.md's own 0x4c shape: -1 (no-op) if already at targetHex, else the
    // least-distant free candidate among {targetHex} + its 6 neighbors.
    int resolveMoveAdjacentTarget(int unitIdx, int targetHex) const;
    // The closest devMoveRangePtr() hex to `targetHex` -- this port's "walk
    // toward the target" fallback. nullopt if nothing's selected/reachable.
    std::optional<int> closestReachableHexToward(int targetHex) const;
    // Auto-dismisses ONLY the incoming half-transition handover/arrival
    // modal at the top of planHalf() -- see this header's own "MODALS (FIX
    // ROUND)" section for why this is NOT called anywhere else (attack-
    // result modals mid-half genuinely pause instead).
    void dismissIncomingHandoverModal(AppContext& ctx);

    BattleScreen& screen_;
    const Roster& roster_;
    const SpreadTable& unitTypes_;
    const SpreadTable& weapons_;
    const AiPrefs& prefs_;
    int totalTurns_;
    Rng& chanceRng_;

    std::optional<AiPlan> currentPlan_;
    size_t orderIndex_ = 0;
    int ordersProcessed_ = 0;
    bool capped_ = false;
    bool halfEnded_ = true;  // true until the first tick() plans a half
    std::string halfStartNotice_;
    // Per-side plan history (array index = BattleState::currentSide),
    // threaded into planAiTurn's own `previous` parameter (ai_planner.h's
    // cross-turn persistence -- sticky groups/strategy).
    std::array<std::optional<AiPlan>, 2> previousPlan_;
};

}  // namespace cwg2
