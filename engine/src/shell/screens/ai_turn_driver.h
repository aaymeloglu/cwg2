#pragma once

#include <array>
#include <optional>
#include <string>
#include <unordered_map>

#include "gamedata/aiprefs.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "rules/ai_planner.h"
#include "rules/rng.h"
#include "shell/screens/battle_screen.h"

namespace cwg2 {

// True when ai_DrlExecuteOrder 00475b00 sends `action` (for a unit of type class `unitClass`) to
// ai_DrlRedirectOrder 00436230: actions 6/7/9/0xa (475b6f..475ba0), and action 3 for classes
// 2/3/4/5/6/0xb/0xc (475ba6..475bce). Its routed rewrite (436274) comes before any selectable test. The
// port's kAttackNearbyTarget (6) and kMoveToScoredHex (9) carry the original's own action numbers.
bool redirectsBeforeSelectable(int action, int unitClass);

// The hex of `range` (a move range: hex id -> cost) nearest `toHex`, at a distance in [minDist, maxDist];
// nullopt if none. Equally near hexes go to the one nearest `tieHex`, then to the lowest hex id (#267), so
// the pick does not depend on the map's iteration order. A stable stand-in until #230: the two driver
// fallbacks that use it (closestReachableHexToward, tryRelocate) have no scan order in the original to
// copy. The DRL funnel walks toward its target through 00498000 (#230) and repositions through 00435700.
// The executor's 0x75 follow-up ai_DrlFindFallbackHex (004780d0, a ring scan in direction order) is dead:
// g_AiOrderResult's only writer 00477660 is called only from 00483e50 (4841e7) with its message id, and no
// 00483e50 call passes 0x75; FUN_004c3570 is the legacy executor 004c0be0's twin. The hex id
// alone is no neutral key: a one-hex ring tie then always goes one column west, and the AI's armies drift
// apart (Stage 54 evidence, re/export/stage54-evidence/).
std::optional<int> nearestHexInRange(const std::unordered_map<int, int>& range, int toHex, int minDist,
                                     int maxDist, int tieHex);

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
//   - any order of a unit routed when it runs -> order 0x47: select, then the
//                              panel's Rally with the computer's answers
//                              (#116, #302; 436274 rewrites first, 475c36
//                              only after the 475bf2 selectable test)
//   - kNoop(1)              -> no-op (confirmed dead in both original switches)
//   - kDigIn(4)             -> issueDigInOrder (00475b00 case 4 + 00476e60
//                              case 4: Rest if dug in, else Dig In, else a
//                              formation flip, else Rest)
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
//   - tryRelocate, a port stand-in with no live counterpart: move to a
//     reachable (devMoveRangePtr) hex 1-2 out from the UNIT'S OWN current
//     hex. On this path the original walks toward the target through
//     00498000 or queues a Dig-In (00476e60 case 3; #230); the executor's
//     0x75 relocation (ai_DrlFindFallbackHex 004780d0) is dead (ai.md 0x75
//     row, Stage 54).
// If NEITHER follow-up finds a legal action, the order falls back to
// issueDigInOrder() (ai.md: the funnel's own move-path-failure fallback
// "queues a fresh Dig-In(4) order", 0x477574).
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
// ================================ str-656 (NEVER SHOWN -- Wave 8 Task S) ================================
// "Enemy troop movements detected! Please wait while we gather
// intelligence." (STRINGTABLE id 656, re/export-resources/string_42.txt) is
// NEVER shown by this port, in ANY form -- not a per-AI-half modal, not a
// once-per-battle modal either. This driver's own `planHalf()` doesn't
// reference it at all; neither does `BattleScreen::enter()`/
// `beginHalfModalSequence`. This is a spec-review ruling (two fix rounds
// deep) on composite evidence, all pointing the same direction:
//   - `battlefield.md`'s own live capture of the battle-OPEN moment itself
//     (12-battle-open-turn-modal.png, a vs-AI BULL1 session -- "Union-side
//     start would run the Confederate AI turn first") shows ONLY the
//     "Confederate Commander: Prepare to issue orders. / Turn 1 out of 48"
//     modal. No str-656, at the exact moment a once-per-battle placement
//     would need it to appear.
//   - `gameplay.md`'s own separate live AI-session capture (lines ~243-252)
//     records the human->AI handover in explicit detail across MULTIPLE AI
//     halves (turn-modal suppression, casualty-report modals mid-half,
//     strip behavior) and never once sees this notice, at battle start OR
//     mid-battle.
//   - `ai.md` (lines ~401-422) independently pins str-656 into
//     `g_ResourceStringCache` slot `0x1e7` -- a DIFFERENT slot than the
//     confirmed AI status-bar family this header's own "MESSAGE-BAR AI
//     STATUS" section below documents (`FUN_00434b70`'s own per-tick
//     consumer reads slot `0x1ee`, 662/663/664's shared family). No
//     consumer of slot `0x1e7` was found among any of the six functions
//     that reference the cache array; `ai.md`'s own best inference, given
//     the string's fog-of-war framing and that it isn't reached from any
//     `ai_Drl*`/turn-advance function, is a **human** turn-start recon
//     delay -- i.e. NOT the AI half at all, contradicting every placement
//     this driver has tried so far (per-AI-half, then once-per-battle).
// The owner's own memory of the original noted seeing a message along
// these lines during play; that memory is NOTED HERE, UNRECONCILED with
// the above -- neither confirmed nor explained by any capture or decompiled
// call site found to date. Given three independent placements have now
// each been captured-contradicted in turn, showing it at ALL is
// unsupported; this is the reopening condition: only re-add str-656
// anywhere in the port once its real trigger site is actually traced
// (`ai.md`'s own citation on what tracing slot `0x1e7`'s consumer would
// take -- computing the slot dynamically, or a caller outside the
// six-function set already checked).
//
// For the historical record: two prior placements were tried and
// superseded in turn -- first a per-AI-half modal (queued at the top of
// EVERY `planHalf()`, via a now-removed `BattleScreen::devQueueNotice` dev
// seam that existed solely for this), then a once-per-battle modal (queued
// once from `BattleScreen::enter()`, gated on the battle having an AI
// seat). Both are gone; this driver's own regression tests
// (`ai_turn_test.cpp`) now assert str-656 is NEVER queued, at battle start,
// at any AI half, or at any later half transition.
//
// ================================ MESSAGE-BAR AI STATUS (Wave 8 Task S) ================================
// The REAL per-half indicator, distinct from str-656 above: non-blocking
// MESSAGE-BAR text (`input_DrawMsgBarText`'s own port -- `BattleHud::
// setMapHint`/`messageText()`, the SAME lane `BattleScreenInput::
// mapHint`/`rejectHint` already use for the human's own mouse-hover hint and
// order-rejection hint), never a modal. Three strings, each pinned to a
// specific decompiled call site (`FUN_00434b70(idx)`'s own string-pointer-
// table read, confirmed by tracing `DAT_005e0ab0[idx]` -> `input_DrawMsgBarText`):
//   - 662 "Opponent Planning Strategy" -- `ai_DrlSetupTurnOrders`
//     (004a6e70:18, `FUN_00434b70(0x1ec)`), unconditional at the top of
//     per-side turn setup. Ported as `planHalf()`'s own `devSetAiStatusHint`
//     call, right where that setup happens. NOT independently observable
//     through this driver's own PUBLIC `tick()` surface, by design of this
//     driver's pre-existing (Task 14) control flow, not something Task S
//     changed: `tick()` fuses "plan a fresh half" and "dispatch its first
//     order" into ONE call whenever a half starts (planHalf() runs, then
//     falls straight through to the first `dispatchOrder()`, which
//     immediately overwrites this with 664 before `tick()` ever returns) --
//     so 662 is real (the call genuinely executes) but momentarily
//     superseded within that same call, never externally visible as its own
//     value. Confirmed by direct code reading, not by an externally
//     observable regression test.
//   - 664 "Opponent Issuing Orders" -- `ai_DrlProcessTurn` (00475740:12,
//     `FUN_00434b70(0x1ee)`), unconditional before EVERY dispatched order
//     while autoplay is live, regardless of that order's own type. Ported as
//     `tick()`'s own `devSetAiStatusHint` call, right before every
//     `dispatchOrder()` (including the terminator -- the original's own
//     call site has no type-based gate either).
//   - 663 "Enemy Troops Moving" -- `input_ApplyMoveCommand` (0044d4e0:14,
//     `FUN_00434b70(0x1ed)`), gated only on `ai_IsAutoPlayEnabled()`, at the
//     top of the SAME move-execution routine both a human's and the AI's own
//     move orders funnel through. Ported as this driver's own private
//     `issueMove()` wrapper (see below), the single call point every
//     `devIssueMove` call site in this file now goes through, so the hint
//     fires for free wherever a move is actually attempted -- matching the
//     original's own "one call site inside the shared executor" shape
//     rather than repeating the hint-set at each of this driver's own three
//     `devIssueMove` sites. JUDGED: the original writes this UNCONDITIONALLY
//     at entry, not gated on the move actually succeeding; this port does
//     the same (before knowing `OrderResult::ok`), so a move attempt that
//     ultimately falls through to a dig-in fallback can leave a stale
//     "Enemy Troops Moving" showing through that fallback's own dispatch --
//     a cosmetic mismatch inherent in the message bar's own last-write-wins
//     nature (the SAME nature that lets 664 simply overwrite 662, and would
//     let a genuine 665 overwrite either, had it been wired), not something
//     this port invents.
// String 665 "Enemy Attack Imminent" is explicitly NOT wired -- its trigger
// site was never traced (coordinator's own note); wiring it would be
// invention, not porting.
// `BattleScreen::devSetAiStatusHint()` is the dev seam both call sites use.
// This driver never CLEARS it directly mid-half (the message bar's own
// last-write-wins semantics do that for free, exactly like the original);
// it DOES clear it once, in `endHalf()`, right before `devFinishEndTurn`
// hands control to the next side -- otherwise stale AI status text would
// sit on the human's own message bar until their first mouse move over the
// map recomputes it (handleEvent's own MouseMove branch, battle_screen.cpp,
// is itself gated on `!aiControlsCurrentSide()` so it never stomps this
// hint back mid-half in the other direction).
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
    //
    // `mapCtx` (Wave 8 Task H fix round, folded to one param per quality-pass
    // review): the SAME map/terrain gamedata `BattleScreen` already owns as
    // plain members for its own movement/orders lanes (`model().set.map`,
    // `tileInfo_`/`terrFx_`/`transFx_`) -- the caller assembles the SAME
    // `AiMapContext{&map, &tileInfo, &terrFx, &transFx}` shape `planHalf()`
    // itself used to reconstruct fresh every call, now passed once at
    // construction and stored by VALUE (the struct is 4 pointers, cheap to
    // copy, and this way `planHalf()` doesn't need to name a live
    // `BattleScreen` member set of its own -- it just reads `mapCtx_`).
    // FIXES A REAL BUG (spec-review Issue 1, MAJOR, pre-fold): before the
    // ORIGINAL fix, `planHalf()`'s own `planAiTurn` call omitted `mapCtx`
    // entirely, so it defaulted to `{}` (all null) -- the Wave 8 Task H
    // scorers/gatherers this driver exists to exercise NEVER fired in any
    // real battle (vs-AI or corpus), silently degrading every one of
    // decision-values 6/8/10/0xb-else/0xc back to the old uniform
    // Move-to-Combat-Line placeholder despite the scorer code itself being
    // correct and unit-tested. Lifetime: the four pointers `mapCtx` carries
    // point into `BattleScreen`'s own plain (non-pointer, non-reallocating)
    // members, which live exactly as long as `screen` itself, which owns
    // THIS driver too (`aiDriver_`, a `unique_ptr` member) -- so a COPY of
    // those pointers is exactly as valid, for exactly as long, as the
    // references this constructor used to hold directly.
    AiTurnDriver(BattleScreen& screen, const Roster& roster, const SpreadTable& unitTypes,
                const SpreadTable& weapons, const AiPrefs& prefs, int totalTurns, Rng& chanceRng,
                const AiMapContext& mapCtx)
        : screen_(screen),
          roster_(roster),
          unitTypes_(unitTypes),
          weapons_(weapons),
          prefs_(prefs),
          totalTurns_(totalTurns),
          chanceRng_(chanceRng),
          mapCtx_(mapCtx) {}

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
    // half actually threads its first half's own plan in. Delegates to
    // previousPlans() below (Stage 9's own whole-array export) rather than
    // indexing previousPlan_ a second, separate way.
    const std::optional<AiPlan>& previousPlanForTest(int side) const {
        return previousPlans()[size_t(side)];
    }

    // ---- Stage 9 save/load seams (Task 3) ----------------------------
    // The whole per-side plan history, exported as a unit -- BattleScreen::
    // buildSaveGame()'s own read path (spec Decision 6: the AI's sticky
    // groups and persisted global strategy survive a reload instead of
    // silently rebuilding from scratch on the next half).
    const std::array<std::optional<AiPlan>, 2>& previousPlans() const { return previousPlan_; }
    // Restores previousPlan_ wholesale -- the load path's own seam
    // (BattleScreen's restore constructor threading). Deliberately does NOT
    // touch currentPlan_/orderIndex_/ordersProcessed_/capped_/halfEnded_: a
    // loaded battle always starts this driver fresh, mid-tick-cycle
    // (`halfEnded_` keeps its own "true until the first tick() plans a
    // half" default) -- only the CROSS-turn history needs to survive a
    // reload, not an in-progress half (a save is never captured mid-AI-half
    // in the first place; buildSaveGame() runs on the human's own turn).
    void restorePreviousPlans(std::array<std::optional<AiPlan>, 2> plans) {
        previousPlan_ = std::move(plans);
    }

private:
    void planHalf(AppContext& ctx);
    void endHalf(AppContext& ctx);
    void dispatchOrder(AppContext& ctx, const AiOrder& order);
    void dispatchDigIn(AppContext& ctx, const AiOrder& order);
    // An action-4 (Dig In) order for the selected `unitIdx`, as the original executes it. 00475b00 case 4:
    // a dug-in unit's order becomes Rest (action 5). Otherwise 00476e60 case 4 submits the first that passes:
    // Dig In at Full (004bb9d0, 476f16); the Engineer's works (004bbf30, #87, not ported); a formation change
    // when the type can change formation, the other formation may dig in on this hex and 0045d9c0 passes
    // (476fe8..4770f1); else Rest at Full (004bb500, 4770fc). Also the move/attack tail's Dig In fallback
    // (the original queues an action-4 order there, 477574).
    void issueDigInOrder(AppContext& ctx, int unitIdx);
    void dispatchRest(AppContext& ctx, const AiOrder& order);
    // The shared move/attack tail (see this header's own "DISPATCH MAP").
    // `selected`: the caller already selected the unit (the original's cases that select before their
    // checks, ai_turn_driver.cpp selectsBeforeChecks).
    void dispatchMoveOrAttack(AppContext& ctx, const AiOrder& order, int targetHex, bool selected = false);
    // 0x72 analog: try attacking one of targetHex's own 6 neighbors.
    bool tryAdjacentAttack(AppContext& ctx, int unitIdx, int targetHex);
    // Port stand-in (no live counterpart; the original walks through 00498000 or digs in, #230; 0x75 is
    // dead): move to a reachable hex 1-2 out from the unit's own; ties toward targetHex.
    bool tryRelocate(AppContext& ctx, int unitIdx, int targetHex);
    // ai.md's own 0x4c shape: -1 (no-op) if already at targetHex, else the
    // least-distant free candidate among {targetHex} + its 6 neighbors.
    int resolveMoveAdjacentTarget(int unitIdx, int targetHex) const;
    // The closest devMoveRangePtr() hex to `targetHex` -- this port's "walk
    // toward the target" fallback; ties to the hex nearest `fromHex` (the
    // unit's own). nullopt if nothing's selected/reachable.
    std::optional<int> closestReachableHexToward(int targetHex, int fromHex) const;
    // str-663 pin (this header's own "MESSAGE-BAR AI STATUS" section): the
    // ONE call point every devIssueMove() call site in this file goes
    // through, so "Enemy Troops Moving" fires wherever a move is actually
    // attempted, matching input_ApplyMoveCommand's own single shared call
    // site rather than repeating the hint-set at each of this file's own
    // three devIssueMove() sites.
    OrderResult issueMove(int col, int row);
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
    // Wave 8 Task H fix round -- see the constructor's own citation. A value
    // member (4 pointers, cheap to copy) rather than 4 separate references.
    AiMapContext mapCtx_;

    std::optional<AiPlan> currentPlan_;
    size_t orderIndex_ = 0;
    int ordersProcessed_ = 0;
    bool capped_ = false;
    bool halfEnded_ = true;  // true until the first tick() plans a half
    // Per-side plan history (array index = BattleState::currentSide),
    // threaded into planAiTurn's own `previous` parameter (ai_planner.h's
    // cross-turn persistence -- sticky groups/strategy).
    std::array<std::optional<AiPlan>, 2> previousPlan_;
};

}  // namespace cwg2
