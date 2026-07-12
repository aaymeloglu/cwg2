#pragma once

#include <array>
#include <optional>
#include <string>
#include <unordered_map>

#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/hex_geometry.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/movement.h"
#include "rules/orders.h"
#include "shell/screens/battle_hud.h"

namespace cwg2 {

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
                      const SpreadTable& weapons, const std::optional<Camera>& camera,
                      std::optional<MoveAnimation>& moveAnim)
        : model_(model),
          undo_(undo),
          hud_(hud),
          unitTypes_(unitTypes),
          tileInfo_(tileInfo),
          terrFx_(terrFx),
          transFx_(transFx),
          weapons_(weapons),
          camera_(camera),
          moveAnim_(moveAnim) {}

    // Task 12 (battlefield.md "Selection model"): right MouseDown -> hex hit-
    // test -> occupant selection, cycling the stack on a repeat right-click.
    // No-op on an empty hex (does NOT clear the current selection) and on a
    // pixelToHex() virtual/off-map result (col or row < 0 -- hex_geometry.h).
    void handleMapRightClick(int x, int y);
    // Stage 6 Task 8: left MouseDown on the map -- the order gesture.
    // Resolves the pixel to a hex and delegates to issueMoveOrder (shared
    // with the devIssueMove test/dev seam on BattleScreen).
    void handleMapLeftClick(int x, int y);
    // The move order itself, hex-id addressed (handleMapLeftClick's own
    // pixel->hex resolution, and BattleScreen::devIssueMove, both call
    // this). No-op unless a unit of the CURRENT side is selected (orders can
    // only be issued for the acting side, matching handleMapRightClick's own
    // model.state.currentSide framing) -- returns a synthetic rejection in
    // that case. A click on an occupied-by-the-ENEMY hex is left inert
    // (attack gesture, Task 10's own left-click path -- not wired here)
    // rather than attempted as a move. Otherwise calls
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
    void resetMoveRange() { moveRange_.reset(); }
    const std::unordered_map<int, int>* moveRangePtr() const { return moveRange_ ? &*moveRange_ : nullptr; }

private:
    BattleModel& model_;
    UndoStack& undo_;
    BattleHud& hud_;
    const SpreadTable& unitTypes_;
    const TileInfoTable& tileInfo_;
    const TerrFxTable& terrFx_;
    const TransFxTable& transFx_;
    const SpreadTable& weapons_;
    const std::optional<Camera>& camera_;
    std::optional<MoveAnimation>& moveAnim_;

    std::optional<std::unordered_map<int, int>> moveRange_;
};

}  // namespace cwg2
