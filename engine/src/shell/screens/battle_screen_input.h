#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/hex_geometry.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/soundfx.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/attack_plan.h"
#include "rules/board_exit.h"
#include "rules/movement.h"
#include "rules/orders.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
#include "rules/turn.h"
#include "shell/prefs.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/unit_cycle.h"

namespace cwg2 {

class SfxPlayer;
class CombatLog;  // Stage 8 W1-C

// Keep the owner-tuned 75 ms drawing time at Fastest. The slider adds
// the original per-point wait to each hex (pins-s53-move.md V6).
inline constexpr double kMoveStepSeconds = 0.075;

// BattleScreen owns the walk while the rules already have the unit at its final hex.
struct MoveAnimation {
    std::vector<int> path;  // computeMovePath's own result, hex-by-hex
    size_t step = 0;
    double elapsed = 0.0;
    // Stage 6 playtest bug 9 -- the sliding sprite. `unitIdx` is the moving
    // unit (model.state.units space); `originHex` is where it started (path
    // excludes the origin), so the very first dwell (step 0, nothing stepped
    // into yet) shows the sprite still on its start hex. The hex currently
    // occupied is originHex for step 0, else path[step-1] (the last hex the
    // camera-recenter loop stepped it into) -- see BattleScreen::render.
    int unitIdx = -1;
    int originHex = -1;
    // The walk voice (BattleScreenInput::startWalkVoice), ended with the walk (004af080 at 45cb64).
    std::optional<std::string> voice;
    // Freeze the step times with the voice. Options and zoom can change mid-walk.
    std::vector<double> durations;
    double remainingSeconds() const;
    ScreenXY offset(const Camera& camera) const;  // 004c5ce0, from the start of the current step
    // The approach M completes before its A is heard or shown (00416c10, #299).
    std::optional<AttackResult> followingAttack;
    bool fleeing = false;  // 0045c1e0 param_4. The next queued step waits for this walk.
};

// Stage 6 Task 10 Step 0 -- the plan's own extraction trigger (Task 8.5's
// quality review measured battle_screen.cpp's MouseDown dispatch at 7
// branches / ~478 code-lines before this task's attack gesture would have
// added an 8th). Owns the order-issuing / gesture-resolution lane: the
// left-click move order, the right-click selection gesture, the dig-in/
// formation button dispatches, the rest-order PREVIEW (the modal's own
// construction stays on BattleScreen -- see prepareRestModal's own note),
// and the message-strip hover hint. Deliberately narrow: camera scroll/key
// handling, the turn-open/resupply MODAL widgets themselves, and turn
// machinery (endTurn/beginHalfModalSequence/...) all stay on BattleScreen --
// this class is the gesture layer BattleScreen::handleEvent forwards to,
// not a general "input" god-object.
//
// Behavior-neutral by construction (Task 10 Step 0's own gate): every method
// here is a verbatim move of a BattleScreen method, same body, same order of
// operations -- the only change is which object's members `model_`/`undo_`/
// `hud_`/the gamedata tables/`camera_` resolve to. Takes its dependencies by
// reference: BattleScreen owns all of them (as it did before this split) and
// must outlive this object -- the same borrowed-dependency lifetime contract
// MapRenderer's own TileSet/etc. citation already establishes in this
// codebase (battle_screen.h's own member-ordering comment applies equally
// here: this class is declared AFTER model_/undo_/hud_ in battle_screen.h so
// those references bind to already-constructed objects).
class BattleScreenInput {
public:
    BattleScreenInput(BattleModel& model, UndoStack& undo, BattleHud& hud, const SpreadTable& unitTypes,
                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                      const SpreadTable& weapons, const SoundFxTable& soundFx,
                      const std::optional<Camera>& camera, std::optional<MoveAnimation>& moveAnim, StdRng& rng,
                      UnitCycle& unitCycle)
        : model_(model),
          unitCycle_(unitCycle),
          undo_(undo),
          hud_(hud),
          unitTypes_(unitTypes),
          tileInfo_(tileInfo),
          terrFx_(terrFx),
          transFx_(transFx),
          weapons_(weapons),
          soundFx_(soundFx),
          camera_(camera),
          moveAnim_(moveAnim),
          rng_(rng) {}

    // Late-bound (BattleScreen's own constructor runs before AppContext
    // exists -- see battle_screen.h's own ctx.sfx citation): BattleScreen::
    // enter(ctx) calls this once, mirroring UnitChromeSet's own "default-
    // constructed here, replaced once the live dependency is known" idiom.
    // nullptr-safe throughout (playUnitVoice/playRow no-op when unset,
    // matching every other ctx.sfx call site in this codebase, e.g.
    // battle_screen.cpp's `if (ctx.music)` guard).
    void setSfx(SfxPlayer* sfx) { sfx_ = sfx; }
    // Stage 8 W1-C: same late-bound pattern as setSfx above, same reason
    // (ctx.combatLog isn't available at this object's own construction time
    // -- BattleScreen::enter(ctx) sets both together). nullptr-safe: every
    // logMove call below is unconditional, CombatLog itself no-ops when
    // unset/unopened.
    void setCombatLog(CombatLog* combatLog) { combatLog_ = combatLog; }
    // Stage 9 Task 11: same late-bound pattern as setSfx/setCombatLog above,
    // same reason (ctx.paths/ctx.prefs aren't available at this object's own
    // construction time) -- BattleScreen::enter(ctx) sets both together. Pays
    // off the "no GameDataPaths handle" gap this class's own issueDigIn/
    // finalizeAttack previously disclosed (combat.h's own resolveAttack
    // citation): both now resolve the
    // REAL Prefs::difficulty and the real turn-schedule day-phase boost via
    // difficultyForRules()/dayPhaseBonusForRules() below instead of the
    // literal-0 defaults. nullptr-safe (headless/test constructions that
    // never call this) -- degrades to the SAME difficulty-0/day-phase-0
    // reading every pre-existing caller already had, not a silent behavior
    // change for them.
    void setPaths(const GameDataPaths* paths) { paths_ = paths; }
    void setPrefs(const Prefs* prefs) { prefs_ = prefs; }

    // Task 12 (battlefield.md "Selection model"): right MouseDown -> hex hit-
    // test -> occupant selection, cycling the stack on a repeat right-click.
    // No-op on an empty hex (does NOT clear the current selection) and on a
    // pixelToHex() virtual/off-map result (col or row < 0 -- hex_geometry.h).
    void handleMapRightClick(int x, int y);
    // Stage 6 Task 8/10: left MouseDown on the map -- the order gesture.
    // Resolves the pixel to a hex; a hex occupied by the OPPOSING side is
    // the attack gesture (issueAttackOrder, Task 10's own left-click path,
    // orders.md's grammar: "left-click adjacent/in-range enemy = attack"),
    // anything else delegates to issueMoveOrder (shared with the
    // devIssueMove test/dev seam on BattleScreen). Returns the attack
    // result for the caller to present (BattleScreen's own modal queue) --
    // nullopt when this click resolved as a move (or a no-op), matching
    // issueMoveOrder's own void-return contract for that path.
    std::optional<AttackResult> handleMapLeftClick(int x, int y);
    // The move order itself, hex-id addressed (handleMapLeftClick's own
    // pixel->hex resolution, and BattleScreen::devIssueMove, both call
    // this). No-op unless a unit of the CURRENT side is selected (orders can
    // only be issued for the acting side, matching handleMapRightClick's own
    // model.state.currentSide framing) -- returns a synthetic rejection in
    // that case. A click on an occupied-by-the-ENEMY hex is left inert here
    // (handleMapLeftClick's own attack-gesture branch handles it instead --
    // Task 10). For a human order with a path, 004651c0 can refuse the
    // requested move and offer a withdrawal (0x74). A deployed indirect
    // battery validates silently and falls through to its attack on failure; any other deployed
    // Range > 1 unit with no path stashes pendingMoveNotice() for NOTICE string 668, and a routed
    // unit stashes it for string 167 before any path work (#455).
    // #76: a completed move that passes boardExitOffer (rules/board_exit.h) on a human seat stashes
    // pendingBoardExit() for BattleScreen's modal 0x76. The last step stops the voice before
    // the modal (45c9ed). An AI seat never asks (00477660 answers 7).
    // A hotseat game (no AI) asks on both sides' moves (§6.2).
    OrderResult issueMoveOrder(int toHexId, bool silentRejection = false);
    // 00476e60. True when a move command was submitted, including a stop in place.
    bool issueAiMoveToward(int unitIdx, int targetHex);
    bool withdrawalPending() const { return pendingWithdrawal_.has_value(); }
    // issueMoveOrder's 0045bd70 NOTICE body (00483e50(0x66, 3, 0, 382, body)): string 167 for a routed
    // unit, string 668 for a deployed battery with no path; nullptr when none. Human seats only.
    // BattleScreen shows it and clears it.
    const char* pendingMoveNotice() const { return pendingMoveNotice_; }
    void clearMoveNotice() { pendingMoveNotice_ = nullptr; }
    // 416b7a waits for the move NOTICE or the 0x74 answer, including the withdrawal walk on Yes.
    bool hasDeferredAttack() const { return deferredAttack_.has_value(); }
    std::optional<AttackResult> takeDeferredAttack();
    std::optional<AttackResult> resolveWithdrawal(bool yes);
    struct PendingBoardExit {
        int unitIdx;
        int value;  // the live list8[side] the prompt shows
    };
    const std::optional<PendingBoardExit>& pendingBoardExit() const { return pendingBoardExit_; }
    void clearPendingBoardExit() { pendingBoardExit_.reset(); }
    // The answer to modal 0x76. Yes applies 'E' (applyBoardExit, which clears the undo stack) and
    // returns its result; No runs the move's tail and returns nullopt. Clears the pending exit.
    std::optional<BoardExitResult> resolvePendingBoardExit(bool yes);

    // Stage 6 Task 10 Commit D: the attack order, hex-id addressed
    // (handleMapLeftClick's own attack-gesture detection, and a future dev
    // seam, both call this). No-op (synthetic rejection, `AttackResult::ok`
    // false) unless a unit of the CURRENT side is selected -- same gate
    // issueMoveOrder's own citation documents. Legality (adjacency/range/
    // supply/already-fired) is the attack ladder's job (attackEligibilityFrom),
    // checked first inside `rules::resolveAttack` -- a rejection leaves `state`
    // untouched. On success: clears `undo_` (gameplay.md §5: "attacks
    // cannot be undone"), recomputes moveRange_ (the attacker's MP/fired
    // state changed), and returns the full delta/outcome summary
    // (`rules::AttackResult`) for BattleScreen's own presentation layer
    // (the result modal's 4 delta rows + Leaders Killed, the retreat-notice
    // modal, the out-of-range rejection modal -- all UI concerns this class
    // deliberately doesn't own). The screen waits for the approach walk before presenting combat.
    // Wave 5 Task M: when `stackChoiceRequired` (rules/combat.h) flags a
    // combat-choice modal for a HUMAN attacker, issueAttackOrder does NOT
    // resolve the attack -- it stashes the pending request here and returns
    // a synthetic no-op AttackResult (ok=false, empty reason) so the caller
    // never mistakes it for a real rejection (check pendingStackChoiceAttack()
    // first, same "query before trusting an empty-looking result" idiom
    // prepareRestModal's own nullopt already establishes). BattleScreen owns
    // the actual modal widget (matching the resupply-modal split: this class
    // exposes the query/resolve pair, never the widget itself) -- see its
    // own citation for the open/dismiss wiring. An AI-controlled attacker
    // never stashes: the trigger's own pinned constant (kBothUnits/
    // kJustCombat) is resolved and passed straight through, matching
    // ai_turn_driver.cpp's own "never opens a modal" gating pattern used
    // elsewhere (bulk resupply, etc.).
    // Stage 14 #10 (P-14): an indirect order asks on its FINAL (post-scatter)
    // hex -- `toHexId` is then that hex and `indirectShot` the already-rolled
    // shot, which the answer resolves without re-planning or re-rolling.
    struct PendingStackChoiceAttack {
        int unitIdx;
        int toHexId;
        StackChoiceModal which;
        std::optional<IndirectShot> indirectShot;
    };
    const std::optional<PendingStackChoiceAttack>& pendingStackChoiceAttack() const {
        return pendingStackChoiceAttack_;
    }
    // Resumes a stashed pending attack with the human's modal answer,
    // clearing the pending state first (so a re-entrant call -- there
    // shouldn't be one, but see issueAttackOrder's own "no cancel" citation
    // -- can never replay the same attack twice). No-op (empty AttackResult)
    // if nothing is pending.
    AttackResult resolvePendingStackChoiceAttack(StackTargetChoice choice);

    AttackResult issueAttackOrder(int toHexId);

    // ---- Stage 14 #10: indirect fire (WEAPON "Indirect?" != 0) -------------
    // 00490430:75-108 for an indirect weapon: legality on the AIMED hex
    // (indirectTargetEligibility), then the empty-hex consent (human: stashed
    // here for BattleScreen's Yes/No modal; AI: 00477660 case 0x77 answers Yes
    // with no draw), then the roll/scatter (rollIndirectShot), then the
    // fish-in-barrel choice on the FINAL hex (P-14), then resolution.
    // issueAttackOrder routes every indirect weapon here (the AI's attacks
    // included, P-5; issueIndirectFireOrder, private below); handleMapLeftClick
    // reaches it through issueAttackOrder for an empty hex only after a move
    // was not issued (P-2). A stashed consent returns a synthetic empty
    // AttackResult -- check pendingIndirectFire() first.
    struct PendingIndirectFire {
        int unitIdx = -1;
        int aimedHexId = -1;
        BattleUnit attackerAtRequest;
        int currentSideAtRequest = 0;
    };
    const std::optional<PendingIndirectFire>& pendingIndirectFire() const { return pendingIndirectFire_; }
    // The consent answer. BOTH answers roll first (00490430:90-108 runs before
    // code 10 is returned); No then returns silently (00490330 case 10).
    AttackResult resolvePendingIndirectFire(bool yes);

    // An attack order held between its ladder and its commit for a Yes/No: what resuming it needs
    // (the aimed and impact hexes, the options so far) and what proves nothing moved while it waited
    // (orderStateUnchanged: the attacker, the impact hex's occupants, the side to move).
    struct HeldAttack {
        int unitIdx, aimedHex, impact;
        AttackOptions options;
        BattleUnit attacker;
        std::vector<std::pair<int, BattleUnit>> targets;
        int currentSide;
    };

    // 0x6a, then 0x6b, belong to the defender, even on a computer turn. Resume the rolled shot once.
    enum class ArtilleryQuestion { kWithdraw, kCounterBattery };
    struct PendingArtilleryQuestion {
        ArtilleryQuestion question;
        HeldAttack order;
    };
    const auto& pendingArtilleryQuestion() const { return pendingArtilleryQuestion_; }
    void clearPendingArtilleryQuestion() { pendingArtilleryQuestion_.reset(); }
    AttackResult resolveArtilleryQuestion(bool yes);

    // 0x67 (00462cf0, 462dda..462e56) asks a 41..60 leader's owner mid-volley; the answer decides
    // the rest of the resolve (the replacement, its mint draw). With a human seat, commitAttack
    // resolves each order on a copy first; when the copy reaches an unanswered human question the
    // order waits here, with the answers so far and the copy's result (`probe`: the events up to
    // the question, the dispatch and hexes of the shot). Each answer resolves again from the
    // untouched state and stream, so the commit asks nothing it has not asked.
    struct PendingLeaderQuestion {
        HeldAttack order;
        AttackResult probe;
        // The event being asked: probe's first unanswered one.
        const LeaderCasualtyEvent& question() const { return *probe.unansweredLeaderQuestion(); }
    };
    const auto& pendingLeaderQuestion() const { return pendingLeaderQuestion_; }
    void clearPendingLeaderQuestion() {
        pendingLeaderQuestion_.reset();
        heldAttackVoiced_ = false;
    }
    AttackResult resolveLeaderQuestion(bool yes);
    // A held melee or short-range order's Attack voice, once, before its first 0x67 box: the
    // wrappers play audio_PlayUnitSfx(A, 3) before CR 2 rolls the leaders (0048aba0, 0048c510,
    // 0048dee0; av.md "Combat-sound timing"). presentAttackCue then skips it for the resolved order.
    void voiceHeldAttack(const AttackResult& probe);
    // 00475450's move-time 0x67 (#457): a human's move click (416a3f on a friendly hex, 416aec on
    // an empty or unspotted one) whose unit's leader is under 61 waits here for the answer. Yes
    // replaces the leader (00462e60(-1, unit), 4754e4) and submits the move; No submits nothing and
    // the click falls through to 416b7a. Returns what the click would have returned.
    struct PendingMoveLeaderQuestion {
        int unitIdx, hexId;
        bool friendlyHex;
    };
    const auto& pendingMoveLeaderQuestion() const { return pendingMoveLeaderQuestion_; }
    std::optional<AttackResult> resolveMoveLeaderQuestion(bool yes);
    void clearPendingMoveLeaderQuestion() { pendingMoveLeaderQuestion_.reset(); }
    // Resolves an already-rolled shot: on a hostile final hex the ranged ladder's
    // notice (490817, human only: pendingOrderNotice_), then the fish-in-barrel check
    // on shot.finalHexId (human: stashed as a pending stack choice carrying the
    // shot; AI: its constant answer), else finalizeAttack. Public as the
    // shot-injection point (BattleScreenTestApi::devFinishIndirectShot).
    AttackResult finishIndirect(int unitIdx, const IndirectShot& shot);

    // ---- Charge (orders.md "1b. Charge"; unit-panel-strip.md "Charge row") ----
    // The mode-icon click, `input_HandleUnitActionClick`'s (`00417d20:29-41`)
    // non-routed branch: BattleScreen tries handleManualRallyClick first, the
    // routed branch, which leaves the charge row alone (`417d8f` sends 0x502
    // twice or not at all). Gate: the side's own panel unit
    // (resolvePanelUnit), not routed, `mp > 1`, and UNITTYPE "Charge?" != 0.
    // A failed gate changes nothing and returns false. Otherwise the click
    // toggles on the charge row's state (row 3 / 7): row clear (state 1) arms
    // and plays SoundFxAction::kCharge, row set (state 2) disarms silently,
    // then the row flips (`ui_FlipPanelRowState` 00478b00). Returns true.
    bool toggleCharge();
    bool chargeArmed(int side) const {
        return (side == 0 || side == 1) && chargeArmed_[size_t(side)];
    }
    // The charge row at state 2, i.e. the last toggle armed.
    bool chargeRowSet(int side) const {
        return (side == 0 || side == 1) && chargeRowSet_[size_t(side)];
    }
    // Drops the armed flag for `side` and nothing else; the row keeps its state.
    // Callers: the melee ladder's disarming refusal rungs (rejectLadderRefusal,
    // #153), toggleCharge's disarm, and resetCharge. Also
    // pushes the cleared state into hud_ (the mode icon's render mirror,
    // battle_hud.h's setChargeArmed).
    void clearChargeArmed(int side) {
        if (side == 0 || side == 1) chargeArmed_[size_t(side)] = false;
        hud_.setChargeArmed(side, false);
    }
    // `input_ResetSelectionUiState` (0042af20): the flag goes to 0 and the
    // playing side's charge row back to 1. The original also runs the row half
    // alone after every executed attack (`00490290`). Called wherever the
    // original runs it: noteSelection, an executed attack (finalizeAttack),
    // the formation, Dig In and Rest applies, and the half change.
    void resetCharge(int side) {
        if (side == 0 || side == 1) chargeRowSet_[size_t(side)] = false;
        clearChargeArmed(side);
    }
    // The ONE funnel every hud_.noteSelection() call goes through (this file's
    // right-click cycle, and BattleScreen's devSelectHex/aiSelectUnit/
    // selectFirstPlayerUnit). A friendly selection is `input_SelectUnitAndSync`
    // (00417010:141), which resets the charge. An enemy selection doesn't reset
    // in the original (00417010:122), but resetting that side here is
    // unobservable: its row can't be clicked until its own half, which resets
    // it again.
    // #103: the selection draws the unit's panel (0044a790 -> 0049de60), and
    // the draw stores a refreshed stat9 (0049d120 49d31b, 0049c5e0 49c6e3).
    // The port stores here, not in the renderer; a later repaint of an
    // unchanged unit writes the same value (00467860 does not read +0x7c).
    void showSelection(int side, int unitIdx) {
        hud_.noteSelection(side, unitIdx);
        hud_.releaseChargeIcon();
        resetCharge(side);
    }
    void noteSelection(int side, int unitIdx) {
        showSelection(side, unitIdx);
        refreshUnitMorale(model_.state, unitIdx, ruleTables());
    }

    void noteCombatSelection(int attackerIdx, int defenderIdx);

    // 00490430 runs before combat can reorder the stack, move a defender or replace the inspection.
    struct RangedPanels {
        int before = -1;
        int impact = -1;
        int reply = -1;
    };
    RangedPanels rangedPanelsAt(int finalHex) const;
    std::optional<RangedPanels> takeRangedPanels() { return std::exchange(rangedPanels_, std::nullopt); }

    // Paid human consent binds the complete route, Charge terms, and unit
    // values until the response. No is 00464a70's code 5 (No_sir, no gameplay
    // change); Yes must validate the accepted request before any movement or
    // formation fatigue.
    struct PendingChargeAttack {
        int unitIdx;
        int toHexId;
        StackTargetChoice choice;
        ChargePlan plan;
        AttackPlan attackPlan;
        BattleUnit attackerAtRequest;
        std::vector<std::pair<int, BattleUnit>> targetsAtRequest;
        BattleUnit pricingUnitAtRequest;
        int currentSideAtRequest = 0;
    };
    const std::optional<PendingChargeAttack>& pendingChargeAttack() const { return pendingChargeAttack_; }
    // Yes rechecks ordinary feasibility, route equivalence and all Charge terms/snapshots,
    // then proceeds (a flank WARNING may follow). Stale consent rejects. No is 00464a70's
    // code 5: No_sir, no gameplay change.
    AttackResult resolvePendingChargeAttack(bool yes);

    // 00491260 rung 9 (code -1) for a human attacker: the accepted plan and its order
    // decisions, held while the WARNING modal 0x65 (string 10) is open.
    struct PendingFlankConfirm {
        AttackPlan plan;
        StackTargetChoice choice = StackTargetChoice::kNone;
        bool charge = false;
        int chargeRolls = 0;
        BattleUnit attackerAtRequest;
        std::vector<std::pair<int, BattleUnit>> targetsAtRequest;
        int currentSideAtRequest = 0;
    };
    const std::optional<PendingFlankConfirm>& pendingFlankConfirm() const { return pendingFlankConfirm_; }
    // 00416c10 416d7a..416d9f: Yes clears the code to 0 and the attack proceeds (after a
    // staleness check); No passes -1 to 00490330 (No_sir).
    AttackResult resolvePendingFlankConfirm(bool yes);

    // 00491260 4915be / 00490430 490817 (Q2): the ladder's NOTICE / SURPRISE box for a
    // human attacker, held before the attack executes (the original shows it inside the
    // ladder, before the approach move). An AI attacker never sees it: 00483e50's
    // audience 3 auto-answers on the AI's turn with no draw (combat.md task-time pins).
    // Nothing can intervene while it is open; resumption re-checks the snapshots anyway.
    struct PendingOrderNotice {
        std::optional<LadderNotice> notice;  // rear or surprise
        AttackPlan plan;                       // the plan to execute (unused for an indirect order)
        StackTargetChoice choice = StackTargetChoice::kNone;
        bool charge = false;
        int chargeRolls = 0;
        std::optional<IndirectShot> indirect;  // an indirect order resumes at its stack choice
        int attackerIdx = -1;
        int targetHexId = -1;                  // the hex whose occupants were snapshotted
        BattleUnit attackerAtRequest;
        std::vector<std::pair<int, BattleUnit>> targetsAtRequest;
        int currentSideAtRequest = 0;
        std::optional<LadderNotice> ammunitionNotice = std::nullopt;  // melee only, after rear or surprise
    };
    const std::optional<PendingOrderNotice>& pendingOrderNotice() const { return pendingOrderNotice_; }
    // OK on the final notice runs the attack after a staleness check.
    AttackResult resolvePendingOrderNotice();

    // Stage 6 Task 8.5: buttons 1-3 (dig-in/formation) + the F hotkey. No-op
    // (synthetic rejection) unless a unit of the CURRENT side is selected,
    // same gate issueMoveOrder's own citation documents.
    //
    // Formation ('F' hotkey, button index BattleHud::kFormationButtonIndex):
    // immediate, no modal (rules::applyFormationToggle's own MP-cost gate is
    // the only legality check) -- undoable, so this pushes onto `undo_` like
    // a move; recomputes moveRange_ (orders.md §3b: formation shifts the
    // terrain-cost table) and the undo button's enabled state.
    OrderResult issueFormationToggle();
    // The ButtonBar1 pre-checks (004bad20 runs 0045d9c0 / 004bb9d0 / 004bb500 before the button's
    // feedback, 00485090): the same-side selection, then the order's own gates (rules
    // checkFormationToggle / checkDigIn / checkRest, 004bbf30 for an Engineer). Refusal is silent with no
    // text: each pre-check first calls a silent twin (0045db30 at 45d9d8, 004bb8b0 at 4bb9d9, 004bb690
    // at 4bb506), so its own 0x66 / 0x71 notices never fire (#272).
    OrderResult checkFormationToggle() const { return checkFormationToggle(ownSideSelection()); }
    OrderResult checkDigIn() const { return checkDigIn(ownSideSelection()); }
    OrderResult checkRest() const { return checkRest(ownSideSelection()); }
    // The same three for a given unit (refused for nullopt).
    OrderResult checkFormationToggle(std::optional<int> unitIdx) const;
    OrderResult checkDigIn(std::optional<int> unitIdx) const;
    OrderResult checkRest(std::optional<int> unitIdx) const;
    // ButtonBar1's icons (#274). The 0x503 repaint keys on DAT_005e1730, the playing side's selection, which
    // input_SelectUnit keeps when an enemy is picked (0044a790: the other side's unit goes to
    // g_DefendingUnitNum): the port's is that side's panel unit, hud_.lastSelected(currentSide)
    // (resolvePanelUnit). Each icon asks the check above for it; nullopt with none.
    std::optional<BattleHud::ButtonBar1Art> buttonBar1Art() const;
    // The playing unit for ButtonBar1 orders, including during an enemy inspection (#131).
    std::optional<int> ownSideSelection() const;
    // The panel selection persists when inspecting the other side (00417010).
    // Returns nullopt for an unset or stale index.
    std::optional<int> resolvePanelUnit(int side) const;

    // The tail every executed order ends with (Move 0044d4e0:26-34, Attack 0044d2b0, Rest 0044cbf0,
    // Dig In 0044cda0, Formation 0044cee0, Rally 0044c850 / 0044ca90): when 0044a670 says the unit can
    // do nothing more, its leftover MP goes to 0 (rules::closeUnitOrder, every seat) and, on a human
    // half, the unit queue flags it done (0044a630, which does nothing under g_AiAutoPlay). The marking
    // does not depend on the Auto-Select option (Q10). The Rest and Rally orders are applied on
    // BattleScreen, which calls this for them.
    void closeOrder(int unitIdx);
    // Auto-Select Next Unit's selection half (#165, A2): inside the tail's spent-unit block,
    // `if ([0x5f3e05] && g_AiAutoPlay == 0) SendMessage(main, WM_COMMAND, 0x9c9e)`. The port's order has
    // presentation still to play (the walk, the result modals), so closeOrder records the unit and
    // BattleScreen issues the Skip once that is over (settleAutoSelect).
    std::optional<int> pendingAutoSkip() const { return pendingAutoSkip_; }
    // Auto-Select Next Unit, [0x5f3e05] (Prefs::autoSelectNextUnit).
    bool autoSelectNextUnit() const { return prefs_ ? prefs_->autoSelectNextUnit : Prefs{}.autoSelectNextUnit; }
    void clearPendingAutoSkip() { pendingAutoSkip_.reset(); }
    // Dig In at `tier` (the 'D' command, 0044cda0): rules::applyDigIn, which CLEARS undo_ on success,
    // then the voice and 300 ms pause for a visible unit on either seat, then the order's tail.
    // Engineer terrain work also redraws and pauses before the selection sync (beforeReselect).
    // BattleScreen::finishBridge handles both waits when the bridge consumed the Engineer.
    DigInResult issueDigIn(SupplyTier tier, const std::function<void(double)>& holdAudio,
                           const std::function<void()>& beforeReselect = {});
    // Rest at `tier` (the 'R' command `input_ApplyRestCommand`, 0044cbf0), for the button and the computer
    // alike: rules::applyRest (004bb760; CLEARS undo_ on success), then the order's tail (closeOrder, 44ccc4:
    // every seat). The voice (audio_PlayUnitSfx(unit, 6), 44cc41..44cc51) and the select-and-sync that
    // resets Charge (004175e0 at 44ccaf, then the 300 ms wait 00485680) each test ai_IsAutoPlayEnabled() == 0
    // (004c0a10), so a computer half's Rest has neither (#307). The human button also satisfies
    // 004b79b0 (own-side unit, always visible) and the command's third word == 0
    // (0044c330's flag: 0 from the button, 004bb17e, and the AI, 47712e/4771ad; only the idle-unit sweep's
    // 4c024c passes 1, and the port's sweepIdleUnitsForAutoRest has no voice). A refusal is returned
    // silently; the button shows its hint (BattleScreen::applyResupplyOrder).
    OrderResult issueRest(SupplyTier tier, const std::function<void(double)>& holdAudio);

    // The resupply ladder's inputs for the Rest and Dig In buttons: validates a same-side selection and
    // computes the supply-pool/ladder inputs the resupply modal needs.
    // nullopt if no own-side unit is selected (no modal should open).
    // Deliberately does NOT build the ResupplyModal itself: that widget
    // (and its style/pendingResupply_ discriminant) is shared with
    // BattleScreen::endTurn's own bulk-resupply path, which this extraction
    // does not touch -- BattleScreen's openRestModal() wrapper turns this
    // request into the actual modal, keeping ONE owner for resupplyModal_.
    struct RestModalRequest {
        int poolAvailable;
        std::array<SupplyTierOption, 5> ladder;
    };
    std::optional<RestModalRequest> prepareRestModal() const;

    // Stage 10 Task 12 (orders.md "1a. Manual Rally", battle_hud.h's own
    // modeIconClicked citation): the preview half of the unit-panel Rally
    // click -- PC_UNIT1 -> input_HandleUnitActionClick's own outcomeCode==2
    // top-level branch. Targets whatever unit the CLICKED PANEL is showing
    // (hud_.lastSelected(currentSide) -- battle_hud.h's own noteSelection
    // citation: each side's panel persists its OWN last selection
    // independently), NOT model_.selectedUnit -- a fix-round correction
    // (spec review MAJOR): the latter is a single global cross-side cursor
    // a right-click on ANY hex moves, so resolving from it let a routed
    // unit's own panel go inert the moment the player right-clicked an
    // enemy to inspect it. hud_.lastSelected(currentSide) is, by
    // construction, always a currentSide unit when set, so there is no
    // separate same-side check to make. Validates ROUTED before calling
    // into rules at all: a non-routed panel unit is Stage 11 Task 5's own
    // Charge arm gesture instead (toggleCharge() answers that branch; this
    // method only ever resolves the Rally question) -- nullopt here means
    // "no gesture", matching prepareRestModal's own nullopt shape for
    // "nothing to open". Once routed, delegates the
    // full precondition+ladder resolution to rules::planManualRally (NO
    // state mutation -- BattleScreen decides whether to show a refusal
    // notice or the confirm modal from the returned plan before anything
    // happens) and stamps the unit's display name via combat_log.h's
    // combatLogUnitLabel -- the SAME roster-join accessor logMove/logAttack
    // already use, not a second copy.
    struct ManualRallyRequest {
        int unitIdx;
        std::string unitName;
        ManualRallyPlan plan;
    };
    std::optional<ManualRallyRequest> prepareManualRally() const;
    // The same request for `unitIdx` directly: the panel click's resolution above, and the computer's
    // Rally (order 0x47's funnel case, which clicks the selected unit's panel; BattleScreen::aiRally).
    std::optional<ManualRallyRequest> manualRallyRequest(int unitIdx) const;

    // The message-strip hint for hovering (x,y) on the map, per
    // battlefield.md's verbatim table -- "" for contexts the oracle never
    // captured a string for (e.g. hovering your own single, unstacked unit).
    std::string mapHint(int x, int y) const;

    // Stage 6 Task 8: recomputes moveRange_ from rules::legalMoves for
    // model_.selectedUnit, or clears it to nullopt when nothing's selected
    // OR the selection belongs to the side that ISN'T currently acting
    // (gameplay.md §1/§12: "shading follows the selected unit of the
    // CURRENT side" -- hotseat never shades for the other side). Called
    // after every selection change (right-click, auto-select at half start,
    // both on BattleScreen) and after every successful move/undo/formation/
    // dig-in/rest -- the plan's own "recompute on selection change and
    // after each move" caching directive; render() just reads the cached
    // result via moveRangePtr(), never recomputes it itself. Public (not the
    // private helper it was on BattleScreen) because BattleScreen's own
    // selectFirstPlayerUnit() and the rest-order confirm branch in
    // handleEvent() both still need to trigger it.
    void recomputeMoveRange();
    // "" no orders issued yet (BattleScreen::enter(), a fresh battle) --
    // narrower than recomputeMoveRange() itself, which would require a
    // valid model_.selectedUnit/currentSide to reproduce the same "nothing
    // selected" outcome at the point enter() resets state.
    void resetMoveRange() { moveRange_.reset(); attackRange_.reset(); indirectBlind_.reset(); }
    const std::unordered_map<int, int>* moveRangePtr() const { return moveRange_ ? &*moveRange_ : nullptr; }
    // Stage 6 playtest bug 10: the enemy hexes the selected current-side unit
    // can attack (rules::planAttack), recomputed alongside moveRange_ in
    // recomputeMoveRange(). MapRenderer excludes these from the move-range
    // shading so attackable enemies render normally instead of greyed. nullptr
    // when nothing actionable is selected (same gate as moveRangePtr()).
    const std::unordered_set<int>* attackRangePtr() const {
        return attackRange_ ? &*attackRange_ : nullptr;
    }
    // 00433150 mark 2: the attackRangePtr() targets an INDIRECT weapon has no
    // LOS to (Line of Fire on) -- MapRenderer draws attackRangeIndirectBlind()
    // on them (P-13). Same lifetime/nullptr gate as attackRangePtr().
    const std::unordered_set<int>* indirectBlindPtr() const {
        return indirectBlind_ ? &*indirectBlind_ : nullptr;
    }

    // Stage 7 Task 6: the unit-action/combat voice lane (re/notes/av.md's
    // `audio_PlayUnitSfx` 004aeff0 caller census). `unitIdx`'s own
    // UnitTypeID (rules::unitTypeIdOf, NOT unitTypeIdx) and LIVE formation
    // (read fresh from model_.state, so a formation-changing action -- e.g.
    // the attack path's own auto-reform -- picks the POST-change voice, av.md
    // §"caller census"'s own read-live-state framing) key the SOUNDFX.TXT
    // scan. No-op (never throws, never crashes) when sfx_ is unset (headless/
    // test contexts, matching every other ctx.sfx call site) or the table has
    // no matching row for this (unitType, formation, action) triple -- e.g.
    // SoundFxAction::kArtyShellImpact on a non-artillery unit type, which the
    // table itself gates (no row exists).
    void playUnitVoice(int unitIdx, SoundFxAction action);
    // 0045c1e0's walk voice (#262): 45c3f3 plays the Movement (0) or, for a fleeing unit, the Rout (2) row
    // with loop count 0 (45c3e8, 004af510 -> AIL_set_sample_loop_count), so it repeats until 004af080 ends
    // it with the walk (45cb64, or 45c9ed before the board-exit modal).
    void startWalk(int unitIdx, int originHex, const std::vector<int>& path, SoundFxAction action);
    void stopWalkVoice(const std::optional<std::string>& wav);
    int walkVoiceStopCountForTest() const { return walkVoiceStops_; }
    // The last walk voice started: its file and its bound in seconds.
    std::optional<std::pair<std::string, double>> lastWalkVoiceForTest() const { return lastWalkVoice_; }
    // The SAME lookup playUnitVoice performs (unitTypeIdOf + selectVoice),
    // minus the play() side effect -- the testable "decision" seam this
    // class's SFX wiring reduces to (SfxPlayer::play is fire-and-forget and
    // not itself observable headless): a test can assert exactly which wav,
    // if any, a given (real unitIdx, action) pair resolves to via a real
    // BattleScreen's own roster/state, without needing an SfxPlayer at all.
    // Exposed via BattleScreenTestApi::devVoiceForUnit, the same dev/test-seam
    // pattern devIssueMove etc. already establish.
    std::optional<std::string> voiceForUnit(int unitIdx, SoundFxAction action) const;
    // Stage 9 Task 11 test seam, same class as voiceForUnit just above: the
    // resolved difficulty/day-phase values issueDigIn/finalizeAttack
    // actually pass to the rules layer (difficultyForRules/
    // dayPhaseBonusForRules, private below), without needing a real RNG roll
    // to observe them indirectly. Exposed via BattleScreenTestApi::
    // devDifficultyForRulesForTest/devDayPhaseBonusForRulesForTest.
    int difficultyForRulesForTest() const { return difficultyForRules(); }
    int dayPhaseBonusForRulesForTest() const { return dayPhaseBonusForRules(); }

    bool visibleOnWalk(int unitIdx, int hexId) const;
    // The rule tables every rules-layer call here takes (ledger S28-1).
    RuleTables ruleTables() const { return {unitTypes_, weapons_, model_.set.map, tileInfo_, terrFx_, transFx_}; }
    // The same over the live map, for resolveAttack's Abatis strip (#61).
    LiveRuleTables liveRuleTables() { return {unitTypes_, weapons_, model_.set.map, tileInfo_, terrFx_, transFx_}; }
    // The ONE builder of the 00466b80 inputs every shell roll passes (the human formation
    // toggle, dig-in, and BattleScreen's rest and half-boundary sweeps): Prefs difficulty, the
    // turn's day-phase boost, no decrement log (only resolveAttack records DEC|).
    StatRollInputs statRollInputsForRules() const {
        return StatRollInputs{difficultyForRules(), dayPhaseBonusForRules(), /*log=*/nullptr, &rng_};
    }
    // The misc/system-bucket UI sounds, resolved by direct row index
    // (SoundFxTable::rowFilename, av.md's own citation) rather than the
    // UnitTypeID/Formation/Action scan -- Butpress.wav (button-strip clicks,
    // battle_screen.cpp's own MouseDown dispatch) and No_sir.wav (order
    // rejections, via rejectHint below). Same nullptr-safety as
    // playUnitVoice.
    void playRow(size_t rowIndex);
    // Test seam, same class as voiceForUnit: how many times playRow(rowIndex)
    // has been requested, counted even when no SfxPlayer is attached.
    int rowPlayCountForTest(size_t rowIndex) const {
        const auto it = rowPlays_.find(rowIndex);
        return it == rowPlays_.end() ? 0 : it->second;
    }
    // Same class: how many times playUnitVoice(_, action) has been requested.
    int unitVoiceCountForTest(SoundFxAction action) const {
        const auto it = unitVoicePlays_.find(int(action));
        return it == unitVoicePlays_.end() ? 0 : it->second;
    }
    // The centralized rejection path the move, formation and dig-in orders here
    // (and battle_screen.cpp's own Rest confirm-handler) funnel through (attack
    // rejections go through presentRefusalCue instead):
    // sets the message-strip hint (hud_.setMapHint, unchanged behavior) AND
    // plays the No_sir.wav rejection voice (av.md: "the actually-audible
    // reject/feedback sound is... audio_PlaySfx(4,1)" -- row 4, NOT the dead
    // 0x41b reject-bark constant ~34 call sites in the original push, per
    // that same citation's own dead-code finding). Reusing THIS port's own
    // already-centralized reject-hint call sites (3 here + Rest's own in
    // battle_screen.cpp) is what "don't scatter 34 call sites" means for a
    // port that never had 34 scattered call sites to begin with -- the
    // centralization the original never had is this port's own answer to
    // the same problem.
    void rejectHint(const std::string& reason, const std::string& fallback);
    // An attack rejection's sound, per the ONE 00490330 table (rules/presentation.h
    // attackRefusalFeedback). It never writes the hint strip: the modal half,
    // BattleScreen::presentAttackResult, shows the text (attackRefusalModalText). A
    // complete no-op while the acting side is AI-controlled (Q12).
    void presentRefusalCue(AttackRefusal refusal);
    void presentAttackCue(const AttackResult& result);
    // Test seam: runs between an approach move and its attack (executeAttackPlan), so a test can make
    // that attack refuse after the move has committed. Unset in every shell, AI and grind run.
    void setAfterApproachMoveForTest(std::function<void(BattleState&)> hook) { afterApproachMoveForTest_ = std::move(hook); }

private:
    BattleModel& model_;
    std::optional<RangedPanels> rangedPanels_;
    UnitCycle& unitCycle_;
    UndoStack& undo_;
    BattleHud& hud_;
    const SpreadTable& unitTypes_;
    const TileInfoTable& tileInfo_;
    const TerrFxTable& terrFx_;
    const TransFxTable& transFx_;
    const SpreadTable& weapons_;
    const SoundFxTable& soundFx_;
    const std::optional<Camera>& camera_;
    std::optional<MoveAnimation>& moveAnim_;
    StdRng& rng_;  // a value type: commitAttack's 0x67 probe resolves on a copy
    // Late-bound via setSfx (above); nullptr until BattleScreen::enter()
    // runs (and in every headless/test construction that never calls it).
    SfxPlayer* sfx_ = nullptr;
    // Stage 8 W1-C: late-bound via setCombatLog (above), same lifetime as
    // sfx_ -- nullptr unless main.cpp's --combat-log flag was given.
    CombatLog* combatLog_ = nullptr;
    // Stage 9 Task 11: late-bound via setPaths/setPrefs (above), same
    // lifetime/nullptr-safety class as sfx_/combatLog_.
    const GameDataPaths* paths_ = nullptr;
    const Prefs* prefs_ = nullptr;

    // Stage 9 Task 11: `Prefs::difficulty`'s int value (`FUN_00466b80`'s own
    // arm selector -- stat_roller.h's statDamageSuccessProbability),
    // 0 (Beginner) when prefs_ is unset -- the SAME degrade every
    // difficulty-blind caller already had.
    int difficultyForRules() const { return rulesDifficulty(prefs_); }
    // 004d03b0:683-686 new-game default on; prefs.ini persists it (no save field).
    bool lineOfFireForRules() const { return prefs_ ? prefs_->lineOfFire : Prefs{}.lineOfFire; }
    // TurnController::isNight for the live turn (TURNTIME column 2 == 1) -- the
    // per-turn rule, read from TURNTIME rather than BattleModel::night (the art flag
    // BattleScreen keeps, unset in rules-only fixtures). false when paths_ is unset.
    bool nightForRules() const {
        return paths_ ? TurnController::isNight(*paths_, model_.set.info, model_.state) : false;
    }
    // The ONE builder of the eligibility options every shell and AI attack path
    // passes to planAttack; it fills every field (ledger S14-2).
    AttackEligibilityOptions eligibilityOptionsForRules() const {
        AttackEligibilityOptions opts;
        opts.lineOfFire = lineOfFireForRules();
        opts.night = nightForRules();
        opts.difficulty = difficultyForRules();
        return opts;  // charge stays kNone: shading and plain feasibility are not Charge consent
    }
    // The builder's options carrying an order's Charge intent (kArmed / kNone): the
    // attack order's own plan and every re-plan of it.
    AttackEligibilityOptions eligibilityOptionsWithCharge(bool charge) const;
    // Stage 9 Task 11: the real turn-schedule day-phase boost (0/4/2 --
    // TurnController::dayPhaseBonus, this file's own setPaths citation),
    // reusing model_'s own set.info/state -- the SAME schedule-index
    // resolution TurnController::isNight already reads, just the full
    // 3-way boost instead of the binary flag. 0 (day) when paths_ is unset.
    int dayPhaseBonusForRules() const {
        return paths_ ? TurnController::dayPhaseBonus(*paths_, model_.set.info, model_.state) : 0;
    }

    // Existing combat, VP, undo, voice and Charge-log owner; called once
    // after the complete plan and any exact approach movement commit.
    // `opts` carries the order's own choice/charge/chargeRolls/indirect; this
    // fills timeOfDayBonus and eligibility (S11-1 posture: no
    // trailing-parameter tail).
    AttackResult finalizeAttack(int unitIdx, int toHexId, AttackOptions opts);
    AttackResult commitAttack(int unitIdx, int toHexId, AttackOptions opts);
    AttackResult askCounterBattery(int unitIdx, int toHexId, int impact, AttackOptions opts);
    AttackResult askArtilleryQuestion(ArtilleryQuestion question, int unitIdx, int toHexId, const AttackOptions& opts);

    // Complete read-only direct/approach ordinary feasibility. Runs before
    // the stack picker and validates indices before any attacker dereference.
    // Suppressing infeasible Specialist pickers is the existing deliberate
    // port improvement over 00491260 (combat.md, Wave 6 Task A).
    bool attackWouldExecute(int attackerIdx, int targetHexId) const;

    // After the melee feasibility probe or a successful ranged ladder, on the
    // final hex. A human waits for the question, the computer answers immediately.
    std::optional<StackTargetChoice> resolveOrDeferStackChoice(
        int unitIdx, int toHexId, std::optional<IndirectShot> shot = std::nullopt);

    // Plans afresh on every entry, including a resumed Specialist answer. The
    // choice identifies a defender; it does not consent to a route or price.
    AttackResult issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice);
    // Revalidates plan equivalence immediately, then executes the accepted
    // path directly. Caller has checked current Charge terms and supply;
    // no asynchronous boundary intervenes before commit.
    AttackResult executeAttackPlan(const AttackPlan&, StackTargetChoice, bool charge, int chargeRolls);
    // Executes `plan` unless it carries the rung-9 flank warning: then a human gets the
    // WARNING modal (pendingFlankConfirm_) and the AI's 00477660 answer 7 refuses, silently.
    AttackResult proceedWithPlan(const AttackPlan& plan, StackTargetChoice choice, bool charge, int chargeRolls);
    AttackResult rejectAttackPlan(const OrderResult& result);
    // rejectAttackPlan for a ladder verdict: first zeroes `side`'s armed Charge when that
    // ladder's rung does (refusalDisarmsCharge). Other rejections keep the flag.
    AttackResult rejectLadderRefusal(int side, LadderKind ladder, const OrderResult& result);
    // finishIndirect after the notice: the fish-in-barrel check, then finalizeAttack.
    AttackResult finishIndirectStackChoice(int unitIdx, const IndirectShot& shot);
    // Whether the state an order was accepted in still holds (the pending modals' port-only
    // defensive check): the side to move, the attacker and the target hex's occupants.
    bool orderStateUnchanged(int attackerIdx, int targetHexId, const BattleUnit& attackerAtRequest,
                             const std::vector<std::pair<int, BattleUnit>>& targetsAtRequest,
                             int currentSideAtRequest) const;
    // Holds an order for a question (HeldAttack), snapshotting the attacker and the impact hex now.
    HeldAttack holdAttack(int unitIdx, int aimedHex, AttackOptions opts) const;
    // A held order's refusal (kAttackChangedReason) when its attacker, targets or side changed while it
    // waited; nullopt when it may resume.
    std::optional<AttackResult> heldAttackRefusal(const HeldAttack& order);
    // issueAttackOrder's indirect route; the caller has validated `unitIdx`
    // (selected, in range, the acting side's).
    AttackResult issueIndirectFireOrder(int unitIdx, int toHexId);
    OrderResult applyMovePath(int unitIdx, std::vector<int> path);
    // Check the approach hex before combat can move the unit or change its value.
    void checkBoardExit(int unitIdx, const std::vector<int>& path);
    // Shared successful-move presentation, in ordinary move ordering.
    std::optional<std::string> startWalkVoice(int unitIdx, SoundFxAction action, double seconds);
    double stepSeconds(int from, int to) const;
    void finishMove(int unitIdx, const std::vector<int>& path, int originHex, int outcomeCodeBefore);

    std::optional<PendingStackChoiceAttack> pendingStackChoiceAttack_;
    std::optional<int> pendingWithdrawal_;
    const char* pendingMoveNotice_ = nullptr;
    struct DeferredAttack {
        int unitIdx;
        int hexId;
    };
    std::optional<DeferredAttack> deferredAttack_;
    void stashMoveNotice(const BattleUnit& unit, const char* body);
    std::optional<PendingBoardExit> pendingBoardExit_;
    std::optional<int> pendingAutoSkip_;
    std::optional<PendingIndirectFire> pendingIndirectFire_;
    std::optional<PendingArtilleryQuestion> pendingArtilleryQuestion_;
    std::optional<PendingLeaderQuestion> pendingLeaderQuestion_;
    bool heldAttackVoiced_ = false;
    std::optional<PendingMoveLeaderQuestion> pendingMoveLeaderQuestion_;
    // The move click after 00475450: the question when due, else submitMoveClick.
    std::optional<AttackResult> moveClick(int hexId, bool friendlyHex);
    // 004161e0 from 00475450's return: the move when `proceed`, then 416b7a's fall-through.
    std::optional<AttackResult> submitMoveClick(int hexId, bool friendlyHex, bool proceed);
    // The charge flag (`DAT_004f4924`), per side since each side's own panel
    // arms it; and the charge row's state 2 (`DAT_005286c8[3|7] == 2`). At
    // click time the playing side's row is 1 or 2, never 0 (every reset runs
    // after the player flip), so a bool holds it.
    std::array<bool, 2> chargeArmed_{};
    std::array<bool, 2> chargeRowSet_{};
    std::optional<PendingChargeAttack> pendingChargeAttack_;
    std::optional<PendingFlankConfirm> pendingFlankConfirm_;
    std::optional<PendingOrderNotice> pendingOrderNotice_;

    std::optional<std::unordered_map<int, int>> moveRange_;
    std::optional<std::unordered_set<int>> attackRange_;
    std::optional<std::unordered_set<int>> indirectBlind_;
    std::unordered_map<size_t, int> rowPlays_;  // rowPlayCountForTest
    std::unordered_map<int, int> unitVoicePlays_;  // unitVoiceCountForTest, keyed by SoundFxAction
    int walkVoiceStops_ = 0;                       // walkVoiceStopCountForTest
    std::optional<std::pair<std::string, double>> lastWalkVoice_;  // lastWalkVoiceForTest
    std::function<void(BattleState&)> afterApproachMoveForTest_;
};

}  // namespace cwg2
