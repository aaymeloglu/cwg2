#pragma once

#include <array>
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
#include "rules/ai_planner.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/orders.h"
#include "rules/rng.h"
#include "rules/turn.h"
#include "shell/prefs.h"
#include "shell/screens/battle_hud.h"

namespace cwg2 {

class SfxPlayer;
class CombatLog;  // Stage 8 W1-C

// Stage 6 Task 8's own move-order camera animation state (BattleScreen::
// update() drives it -- see that method's own citation on why the unit
// sprite itself doesn't visually interpolate, only the camera pans through
// the path). Hoisted out of BattleScreen (where it started as a private
// nested struct) so issueMoveOrder/handleMapLeftClick -- now here -- can
// still start it exactly as they did before this split; BattleScreen keeps
// OWNING the `std::optional<MoveAnimation>` itself (passed by reference,
// same as moveRange_ used to be) since update()/moveAnimating()/the undo
// button's `moveAnim_.reset()` are all BattleScreen-only concerns this
// extraction doesn't touch.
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
                      const std::optional<Camera>& camera, std::optional<MoveAnimation>& moveAnim, Rng& rng)
        : model_(model),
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
    // finalizeAttack previously disclosed (orders.h's own RestDigInStatParams
    // citation, combat.h's own resolveAttack citation): both now resolve the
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
    // Task 10) rather than attempted as a move. Otherwise calls
    // rules::computeMovePath (for the animation) + rules::executeMove (the
    // actual order, NO preview/confirm -- gameplay.md §1's "commits
    // immediately"); on success recomputes moveRange_, the undo button's
    // enabled state, and starts moveAnim_ (BattleScreen's own animation
    // state, referenced here -- see the MoveAnimation citation above); on
    // rejection sets the message-strip hint from OrderResult::reason
    // (silent -- no "No, sir" voice asset: this port has no one-shot SFX
    // player anywhere yet, movement.cpp's own executeMove citation covers
    // the research).
    OrderResult issueMoveOrder(int toHexId);

    // Stage 6 Task 10 Commit D: the attack order, hex-id addressed
    // (handleMapLeftClick's own attack-gesture detection, and a future dev
    // seam, both call this). No-op (synthetic rejection, `AttackResult::ok`
    // false) unless a unit of the CURRENT side is selected -- same gate
    // issueMoveOrder's own citation documents. Legality (adjacency/range/
    // supply/already-fired) is `rules::canAttackHex`'s own job, checked
    // first inside `rules::resolveAttack` -- a rejection leaves `state`
    // untouched. On success: clears `undo_` (gameplay.md §5: "attacks
    // cannot be undone"), recomputes moveRange_ (the attacker's MP/fired
    // state changed), and returns the full delta/outcome summary
    // (`rules::AttackResult`) for BattleScreen's own presentation layer
    // (the result modal's 4 delta rows + Leaders Killed, the retreat-notice
    // modal, the out-of-range rejection modal -- all UI concerns this class
    // deliberately doesn't own, matching the "gesture layer, not a general
    // input god-object" framing at the top of this file). Sound/animation
    // are NOT wired here: combat.md's own Task 3 Step 7c pass didn't
    // confidently pin the Smacker-clip integration (located, not port-
    // integrated) and no one-shot SFX player exists yet (the SAME deferral
    // issueMoveOrder's own "No, sir" citation already documents) -- instant
    // resolution + the result modal is this port's own documented
    // substitute, per the plan's own contingency for this exact gap.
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
    struct PendingStackChoiceAttack {
        int unitIdx;
        int toHexId;
        StackChoiceModal which;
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

    // ---- Stage 11 Task 5: Charge (orders.md "1b. Charge") -----------------
    // The arm gesture -- `input_HandleUnitActionClick`'s (`00417d20:29-41`)
    // NON-routed branch, entered only once handleManualRallyClick's own
    // routed/Rally branch has already been ruled out (BattleScreen's panel-
    // click dispatch tries that FIRST, same "arm gesture is the routed
    // branch's sibling, not its replacement" reading the pin's own Flow
    // step 1 establishes). Gate: `hud_.lastSelected(currentSide)` names an
    // own-side unit (same "the panel's OWN displayed unit, not model_.
    // selectedUnit" framing prepareManualRally's own fix-round citation
    // documents), `mp > 1`, and UNITTYPE.TXT's own "Charge?" column != 0 for
    // that unit's type. Idempotent by construction (armed=true set every
    // time the gate passes, not toggled) -- a second click on an
    // already-armed unit re-plays the Charge voice and leaves the flag
    // exactly as armed as before, matching this port's own simplified
    // reading of the pin's raw `DAT_005286c8[panel*3]==1/==2` compact-vs-
    // expanded-view split (this port's panel click has no such split -- see
    // this method's own .cpp citation for the full reasoning). Returns
    // whether the gesture actually armed anything (false = gate failed, no
    // state change, no voice) so BattleScreen's panel-click dispatch can
    // fall through cleanly. Plays SoundFxAction::kCharge (SOUNDFX action 4)
    // on success via the SAME playUnitVoice lane every other order-issuing
    // gesture uses.
    bool armCharge();
    bool chargeArmed(int side) const {
        return (side == 0 || side == 1) && chargeArmed_[size_t(side)];
    }
    // Drops the armed flag for `side` with NO side effect beyond that (no
    // voice, no notice) -- used by noteSelection() (a fresh selection
    // invalidates any earlier arm) and by the attack path (armCharge's own
    // "any attack by the unit clears" contract, issueAttackOrderWithChoice's
    // own .cpp citation). Also pushes the cleared state into hud_ (the mode-
    // icon's own render-state mirror, battle_hud.h's own setChargeArmed
    // citation) so the icon and the logic-layer truth can never drift.
    void clearChargeArmed(int side) {
        if (side == 0 || side == 1) chargeArmed_[size_t(side)] = false;
        hud_.setChargeArmed(side, false);
    }
    // Stage 11 Task 5 fold: the ONE funnel every hud_.noteSelection() call in
    // this codebase now goes through (this file's own right-click cycle,
    // and BattleScreen's devSelectHex/aiSelectUnit/selectFirstPlayerUnit) --
    // clears `side`'s charge-armed flag alongside the note, so a fresh
    // selection can never leave a stale arm pointed at whatever unit used to
    // be shown. Public (not the private helper the brief's own first-pass
    // framing suggested) precisely because 3 of its 4 call sites are on
    // BattleScreen, not this class.
    void noteSelection(int side, int unitIdx) {
        hud_.noteSelection(side, unitIdx);
        clearChargeArmed(side);
    }

    // Wave 5 Task M's PendingStackChoiceAttack's own sibling: a Charge that
    // needs a human confirm (ChargePlan::needsConfirm) stashes here instead
    // of resolving immediately -- BattleScreen notices pendingChargeAttack()
    // and opens the charge confirm modal (format 37, plan.cost); Yes replays
    // via resolvePendingChargeAttack(true) (AttackOptions{charge=true,
    // chargeRolls=plan.rollsUsed}, the ALREADY-RESOLVED roll count -- planCharge
    // draws no RNG, so replaying is exactly equivalent to rolling fresh, the
    // SAME reasoning ManualRallyRequest's own citation documents for Rally).
    struct PendingChargeAttack {
        int unitIdx;
        int toHexId;
        StackTargetChoice choice;
        ChargePlan plan;
    };
    const std::optional<PendingChargeAttack>& pendingChargeAttack() const { return pendingChargeAttack_; }
    // A refused Charge plan (kLosingHeart/kInsufficientMorale/
    // kNotEnoughSupply) is presented as a NOTICE (ctx.screens->showNotice),
    // not a modal -- mirroring handleManualRallyClick's own refusal
    // presentation, NOT the ordinary out-of-range attack rejection's modal
    // (presentAttackResult's own citation) -- so it can't travel inside the
    // AttackResult a caller would otherwise hand straight to
    // presentAttackResult. This is the "query before trusting an
    // empty-looking result" idiom pendingStackChoiceAttack()/
    // prepareRestModal's own nullopt already establish: a caller checks this
    // BEFORE presentAttackResult, same three-way branch shape
    // pendingStackChoiceAttack()/pendingChargeAttack() already need.
    // Move-out-and-clear on read (like resolvePendingChargeAttack's own
    // pending_.reset()) so a second, unrelated call never re-shows a stale
    // notice.
    std::optional<std::string> consumeChargeRefusalNotice() { return std::exchange(chargeRefusalNotice_, std::nullopt); }
    // Yes: commits the already-resolved plan (issueAttackOrderExecute with
    // charge=true, chargeRolls=plan.rollsUsed), bypassing armCharge's own
    // gate/planCharge's own re-derivation entirely -- the plan was already
    // computed once, by issueAttackOrderWithChoice, at click time; replaying
    // it here is a REPLAY, not a fresh decision (orders.md's own "on modal
    // No, nothing" reading applies symmetrically: No clears the pending
    // state and returns an empty AttackResult, no state change, no log).
    AttackResult resolvePendingChargeAttack(bool yes);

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
    // Dig-in (button index BattleHud::kDigInButtonIndex): immediate, no
    // modal (gameplay.md §4: no ladder shown for dig-in, unlike rest) --
    // CLEARS undo_ on success (orders.h's own citation), recomputes
    // moveRange_ (MP just zeroed).
    OrderResult issueDigIn();

    // Rest ('R' hotkey, button index BattleHud::kRestButtonIndex): the
    // PREVIEW half of the rest order -- validates a same-side selection and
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
    // panelClicked citation): the preview half of the unit-panel Rally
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
    // Charge arm gesture instead (armCharge() answers that branch; this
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
    void resetMoveRange() { moveRange_.reset(); attackRange_.reset(); }
    const std::unordered_map<int, int>* moveRangePtr() const { return moveRange_ ? &*moveRange_ : nullptr; }
    // Stage 6 playtest bug 10: the enemy hexes the selected current-side unit
    // can attack (rules::canAttackHex), recomputed alongside moveRange_ in
    // recomputeMoveRange(). MapRenderer excludes these from the move-range
    // shading so attackable enemies render normally instead of greyed. nullptr
    // when nothing actionable is selected (same gate as moveRangePtr()).
    const std::unordered_set<int>* attackRangePtr() const {
        return attackRange_ ? &*attackRange_ : nullptr;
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
    // TABLE ITSELF gates (no row exists) rather than a separate class/
    // weapon-range check this port would otherwise have to invent (see
    // finalizeAttack's own citation). Public so battle_screen.cpp's Rest
    // confirm-handler (a different translation unit -- the Rest order's own
    // resolution lives on BattleScreen, not here, orders.h's own "same
    // ladder widget" framing) reuses the SAME lookup rather than a second
    // copy.
    void playUnitVoice(int unitIdx, SoundFxAction action);
    // The SAME lookup playUnitVoice performs (unitTypeIdOf + selectVoice),
    // minus the play() side effect -- the testable "decision" seam this
    // class's SFX wiring reduces to (SfxPlayer::play is fire-and-forget and
    // not itself observable headless): a test can assert exactly which wav,
    // if any, a given (real unitIdx, action) pair resolves to via a real
    // BattleScreen's own roster/state, without needing an SfxPlayer at all.
    // Exposed via BattleScreen::devVoiceForUnit, the same dev/test-seam
    // pattern devIssueMove etc. already establish.
    std::optional<std::string> voiceForUnit(int unitIdx, SoundFxAction action) const;
    // Stage 9 Task 11 test seam, same class as voiceForUnit just above: the
    // resolved difficulty/day-phase values issueDigIn/finalizeAttack
    // actually pass to the rules layer (difficultyForRules/
    // dayPhaseBonusForRules, private below), without needing a real RNG roll
    // to observe them indirectly. Exposed via BattleScreen::
    // devDifficultyForRulesForTest/devDayPhaseBonusForRulesForTest.
    int difficultyForRulesForTest() const { return difficultyForRules(); }
    int dayPhaseBonusForRulesForTest() const { return dayPhaseBonusForRules(); }
    // The misc/system-bucket UI sounds, resolved by direct row index
    // (SoundFxTable::rowFilename, av.md's own citation) rather than the
    // UnitTypeID/Formation/Action scan -- Butpress.wav (button-strip clicks,
    // battle_screen.cpp's own MouseDown dispatch) and No_sir.wav (order
    // rejections, via rejectHint below). Same nullptr-safety as
    // playUnitVoice.
    void playRow(size_t rowIndex);
    // The centralized rejection path every order-issuing method here (and
    // battle_screen.cpp's own Rest confirm-handler) already funnels through:
    // sets the message-strip hint (hud_.setMapHint, unchanged behavior) AND
    // plays the No_sir.wav rejection voice (av.md: "the actually-audible
    // reject/feedback sound is... audio_PlaySfx(4,1)" -- row 4, NOT the dead
    // 0x41b reject-bark constant ~34 call sites in the original push, per
    // that same citation's own dead-code finding). Reusing THIS port's own
    // already-centralized reject-hint call sites (4 here + Rest's own in
    // battle_screen.cpp) is what "don't scatter 34 call sites" means for a
    // port that never had 34 scattered call sites to begin with -- the
    // centralization the original never had is this port's own answer to
    // the same problem.
    void rejectHint(const std::string& reason, const std::string& fallback);

private:
    BattleModel& model_;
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
    Rng& rng_;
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
    // arm selector -- combat.h's own statDamageSuccessProbability citation),
    // 0 (Beginner) when prefs_ is unset -- the SAME degrade every
    // difficulty-blind caller already had.
    int difficultyForRules() const { return prefs_ ? static_cast<int>(prefs_->difficulty) : 0; }
    // Stage 9 Task 11: the real turn-schedule day-phase boost (0/4/2 --
    // TurnController::dayPhaseBonus, this file's own setPaths citation),
    // reusing model_'s own set.info/state -- the SAME schedule-index
    // resolution TurnController::isNight (battle_screen.h's devIssueRest)
    // already reads, just the full 3-way boost instead of the binary flag. 0
    // (day) when paths_ is unset.
    int dayPhaseBonusForRules() const {
        return paths_ ? TurnController::dayPhaseBonus(*paths_, model_.set.info, model_.state) : 0;
    }

    // resolveAttack + its bookkeeping, shared by issueAttackOrder's direct and
    // move-and-attack paths: on success the undo button + shading refresh; on
    // rejection the out-of-range map hint (the map hint is neither read nor
    // invalidated by the move-and-attack rollback, so that branch does its undo
    // housekeeping after this returns). Returns the raw AttackResult. `choice`
    // (Wave 5 Task M) is always already resolved by the time this runs --
    // resolveOrDeferStackChoice's own citation is where the modal decision
    // happens, upstream of every finalizeAttack call site. `charge`/
    // `chargeRolls` (Stage 11 Task 5) thread straight into resolveAttack's
    // own AttackOptions -- see issueAttackOrderExecute's own citation for
    // where these two are decided; finalizeAttack itself does not decide
    // anything about Charge, only forwards.
    AttackResult finalizeAttack(int unitIdx, int toHexId, StackTargetChoice choice, bool charge = false,
                               int chargeRolls = 0);

    // Stage 11 Task 5 fold: the shared "which unit is THIS panel showing"
    // resolution prepareManualRally() and armCharge() both need (own
    // citation, at the definition) -- nullopt for an unset or stale/
    // out-of-range lastSelected() index, never a crash.
    std::optional<int> resolvePanelUnit(int side) const;

    // Wave 6 Task A (owner repro: a LIMBERED artillery piece attacking a live
    // 2-stack got the "fish in a barrel" choice modal, and only THEN, after
    // the human answered, was the attack rejected by the unlimber gate) [RE
    // FUN_00490430:47-63 -- busy/unlimber/MP/range/supply eligibility runs
    // BEFORE its own :139-144 modal trigger]: whether resolveAttack (this
    // header's own function, immediately below) would actually EXECUTE this
    // attack from the attacker's CURRENT hex/MP. Wave 6 Task C (attack-
    // eligibility centralization): now a thin caller of
    // rules::attackEligibilityFrom (combat.h) -- the SAME predicate
    // recomputeMoveRange's own shading overlay probes per candidate firing
    // hex, here queried at the attacker's live hexId/mp. attackEligibilityFrom
    // composes the EXACT SAME three-gate sequence (canAttackHex's whole-set
    // gates + unlimber gate + withinWeaponReach, then
    // computeAttackFormationPreview/computeAttackMpCostPreview) resolveAttack's
    // own preamble runs, in the same order -- one shared implementation, not a
    // second copy that could drift. It is READ-ONLY (touches no BattleUnit
    // field, unlike the old canAttackHex/prepareAttackFormation/
    // checkAttackMpCost trio this function used to call directly, where
    // prepareAttackFormation charges MP and flips formation on a real
    // BattleState& -- this probe used to run that trio on a throwaway COPY of
    // model_.state for exactly that reason). No copy is needed anymore:
    // model_.state itself is never touched, by construction, not by
    // discipline.
    //
    // DELIBERATE ARM-B DIVERGENCE (spec-review catch, Wave 6 Task A fix
    // round; re/notes/combat.md's own "Wave 6 Task A" section has the full
    // writeup): Arm A's own source (FUN_00490430) is genuinely gate-order-
    // faithful -- this probe just reproduces its early-return-before-modal
    // shape. Arm B's source (combat_DrlCanWeAttack, 00491260:78-98) is NOT:
    // its own Specialist-picker trigger at :91-98 fires UNCONDITIONALLY on
    // class==3 && occupancy==2 -- only the "busy"/"no move-path" cases
    // early-return before it, while an MP-shortfall or move-up-reachability
    // failure still shows the picker and rejects AFTER the human answers.
    // This function suppresses the modal uniformly for BOTH arms anyway,
    // on the owner's own stated principle ("clearly I shouldn't [see the
    // modal] since no attack is possible") -- a documented port-side
    // improvement over 00491260's own control flow, not a fidelity claim
    // about it. Do not "fix" this back into decomp-symmetry with 00491260.
    bool attackWouldExecute(int attackerIdx, int targetHexId) const;

    // Wave 5 Task M: the SAME trigger the screen must ask a human about
    // (rules::stackChoiceRequired) resolved to a concrete answer -- kNone
    // when no modal applies (the overwhelming common case, every
    // pre-existing attack, OR -- Wave 6 Task A -- an attack that would be
    // rejected on eligibility grounds before ever reaching the modal, see
    // attackWouldExecute's own citation), the AI's own pinned constant when
    // the attacker's side is AI-controlled (model_.aiControlled, no modal),
    // or nullopt when a HUMAN attacker needs to answer first (this call
    // stashes pendingStackChoiceAttack_ and the caller must stop --
    // BattleScreen notices the pending state and opens the modal). Checked
    // at the TOP of issueAttackOrderWithChoice's own dispatch -- i.e. BEFORE
    // any move-and-attack repositioning -- matching the original's own
    // architecture: combat_DrlCanWeAttack (Arm B)/FUN_00490430 (Arm A) both
    // run as part of the LEGALITY check, upstream of any move-up command
    // input_HandleAttackClick would otherwise insert. A kNone returned here
    // because attackWouldExecute failed falls straight through to the
    // ordinary finalizeAttack/resolveAttack call below, which independently
    // re-derives and surfaces the SAME rejection reason/beepOnly -- the
    // rejection presentation is byte-identical to any other illegal target,
    // never a special case.
    std::optional<StackTargetChoice> resolveOrDeferStackChoice(int unitIdx, int toHexId);

    // The shared body of issueAttackOrder/resolvePendingStackChoiceAttack --
    // the Charge decision (armCharge's own gate having already run at click
    // time; this is planCharge's own gate, orders.md's own citation), then
    // the move-and-attack branch + both finalizeAttack call sites, now
    // parameterized on an ALREADY-RESOLVED `choice` so both the synchronous
    // (no modal needed) and resumed-after-modal paths share one
    // implementation. Reads chargeArmed_[sel.side] directly (unlike `choice`,
    // which the CALLER already resolved) because a charge decision -- unlike
    // a stack-choice modal answer -- is made FRESH every call: it depends on
    // `fromHexId` (current hex, or the move-and-attack approach hex), which
    // this function is the only place that knows before dispatch.
    AttackResult issueAttackOrderWithChoice(int unitIdx, int toHexId, StackTargetChoice choice);
    // The actual dispatch (move-and-attack-or-direct) body issueAttackOrder
    // WithChoice extracts to, parameterized on an ALREADY-DECIDED charge
    // outcome -- shared by issueAttackOrderWithChoice's own free-charge/
    // not-applicable fallthrough AND resolvePendingChargeAttack's Yes replay
    // (which skips the charge DECISION entirely: the plan was already
    // resolved once, at click time, and orders.md's own "attemptRally draws
    // no RNG" reasoning makes replaying it here exactly equivalent to
    // deciding fresh). This is the SAME body issueAttackOrderWithChoice used
    // to inline directly before this task; splitting it out is what lets the
    // confirmed-Yes path skip the chargeArmed_/planCharge re-derivation a
    // second call to issueAttackOrderWithChoice would otherwise repeat (and
    // could, in principle, re-clear an already-cleared flag or re-roll a
    // plan whose numbers the confirm modal already showed the player).
    AttackResult issueAttackOrderExecute(int unitIdx, int toHexId, StackTargetChoice choice, bool charge,
                                         int chargeRolls);

    // The approach hex for a move-and-attack (Stage 6 pass 5 item 2): the
    // cheapest-to-reach hex in moveRange_ that is itself within `weaponRange` of
    // `targetHexId` (a firing position the unit can move to this turn). nullopt if
    // none is reachable. See the .cpp for the flagged divergence from the pin's
    // exact penultimate-of-path choice (00416c10:106).
    std::optional<int> selectApproachHex(int unitIdx, int targetHexId, int weaponRange) const;

    std::optional<PendingStackChoiceAttack> pendingStackChoiceAttack_;
    // Stage 11 Task 5: armCharge's own truth (chargeArmed()/clearChargeArmed()
    // above are thin accessors over this) -- per-side since the arm gesture
    // is scoped to whichever unit hud_.lastSelected(side) currently names for
    // that side's own panel, mirroring pendingManualRally_'s "per-purpose
    // payload, not modal-owner state" framing (battle_screen.h's own S10-5
    // fold citation).
    std::array<bool, 2> chargeArmed_{};
    std::optional<PendingChargeAttack> pendingChargeAttack_;
    std::optional<std::string> chargeRefusalNotice_;

    std::optional<std::unordered_map<int, int>> moveRange_;
    std::optional<std::unordered_set<int>> attackRange_;
};

}  // namespace cwg2
