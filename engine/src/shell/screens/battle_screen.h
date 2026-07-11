#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <string>

#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/map_bits.h"
#include "battle/map_renderer.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "battle/unit_sprites.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "rules/turn.h"
#include "shell/notice.h"
#include "shell/screen.h"
#include "shell/screens/battle_hud.h"
#include "ui/wood_style.h"

namespace cwg2 {

// GamePhase::Battle (Stage 5 Task 10): the scrollable, keyboard-navigable
// battlefield. enter() builds the terrain/unit rendering stack (TileSet,
// UnitSpriteSet, MapBitsSet, ModifierCells, MapRenderer) from the model's
// ScenarioSet and opens on a turn-announcement modal (battlefield.md "The
// battle screen") that auto-selects the player's first at-start unit on
// dismiss. Task 11 fills the real HUD (BattleHud: dual unit panels, button
// strip + hints, minimap window); Task 12 adds right-click selection, which
// will drive BattleHud::noteSelection the same way the post-modal auto-select
// already does.
class BattleScreen : public Screen {
public:
    // model must already be fully loaded (ScenarioSet parsed, playerSide and
    // night decided) — loading happens BEFORE the screen swap, in whichever
    // screen builds it, so a bad scenario's error surfaces there and this
    // screen is never asked to render a half-loaded set.
    explicit BattleScreen(BattleModel model);

    GamePhase phase() const override { return GamePhase::Battle; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer&) override;
    // battlefield.md "Animation / palette": no shimmer/cycling observed
    // anywhere on the battle screen.
    bool wantsPaletteCycle() const override { return false; }

    // --- Test seams ---
    const BattleModel& model() const { return model_; }
    // The composed turn-modal text ("<Side> Commander: ..." \n "Turn 1 out
    // of N"), cached independent of the modal's own lifetime so a test can
    // assert on it before AND after dismiss.
    const std::string& turnModalMessage() const { return turnModalMessage_; }
    bool turnModalOpen() const { return turnModal_ != nullptr; }
    // The most recently shown reinforcement-arrival modal's text (gameplay.md
    // §6b), cached the same way turnModalMessage_ is -- readable before AND
    // after that modal dismisses. Empty until the first one ever shows.
    const std::string& arrivalModalMessage() const { return arrivalModalMessage_; }
    const Camera* camera() const { return camera_ ? &*camera_ : nullptr; }
    const BattleHud& hud() const { return hud_; }
    // Dev/debug seam (Round-3 Item 3, rail render-debug): lets main.cpp's
    // --scroll flag move the camera to an arbitrary hex before a --screenshot
    // dump, since the normal camera-centering logic only ever lands on the
    // selected unit's own hex. No gameplay path calls this.
    Camera* devCamera() { return camera_ ? &*camera_ : nullptr; }

private:
    // Index into model_.set.roster.units (a ROSTER index, NOT a
    // model_.state.units index -- this scan needs org-table membership,
    // which BattleUnit doesn't mirror, so it stays a roster-level lookup;
    // callers convert via model_.state.stateIndexForRoster before writing
    // to selectedUnit) of the unit FUN_00449cb0 (battlefield.md "SELECTION
    // LOGIC -- ANSWERED", Task 13) selects for `side`: the first ORG-table-
    // order org matching `side` (Corps echelon), then that org's highest-
    // UNITTYPE.TXT-class-priority member (class 4 preferred, falling
    // through 11/12/{7,8,9,10}/2/3/6/5/1) among units CURRENTLY on the map
    // (live BattleUnit::arrivalTurn < 1 -- Stage 6 Task 7: reads the
    // on-board state, not the static roster snapshot, so a reinforcement
    // that has since arrived is eligible too, matching the original's own
    // live-struct read) with move points remaining -- NOT roster/file
    // order, NOT simply "first unit of the matching side." nullopt if that
    // side has no on-board units reachable this way. Stage 6 Task 7:
    // parameterized by `side` (was hardcoded to model_.playerSide) so the
    // SAME scan drives auto-select at every half's start, not just the
    // battle's opening one -- centerCameraOnFirstPlayerUnit/
    // selectFirstPlayerUnit both call it with model_.state.currentSide,
    // the authority for "whose half is this" (plan: "BattleState::
    // currentSide replaces every Stage 5 playerSide proxy").
    std::optional<int> findFirstPlayerUnit(int side) const;
    void centerCameraOnFirstPlayerUnit();
    void selectFirstPlayerUnit();

    // Stage 6 Task 7: end-turn (button click or the Cmd/Ctrl-T accelerator)
    // -> TurnController::endHalf() -> a modal sequence of up to three
    // messages (beginHalfModalSequence, below) -> auto-select + camera-
    // center once every modal in the sequence has been dismissed
    // (handleEvent's turnModal_ branch drains modalQueue_ via
    // openNextModal()).
    void endTurn(AppContext& ctx);
    // Builds the modal sequence for one endHalf() transition, in the order
    // the player sees them: (1) `result.endingSideArrivals`' combined
    // arrival modal, if any -- round-3 spec review: the ending side's own
    // same-half retry pass is genuinely modal-worthy, not silent (see
    // rules/turn.h's own citation); (2) the handover modal for
    // model_.state's now-current side/turn (also sets turnModalMessage_,
    // the existing test seam); (3) `result.arrivals`' combined arrival
    // modal, if any. Queues them into modalQueue_ and opens the first via
    // openNextModal(). Shared by enter() (turn 1's opening modal, an
    // EndHalfResult{} default -- no arrivals possible before any half has
    // run, so the queue is just the one handover message) and endTurn()
    // (every subsequent half).
    void beginHalfModalSequence(AppContext& ctx, const EndHalfResult& result);
    // gameplay.md §6b: "<name> (<org>), <type> has arrived." per formation,
    // joined one-per-line into ONE combined modal (orders.md §5c's own
    // note: Ghidra-ambiguous whether the original shows one modal per
    // formation or one combined; the plan's amendment picks combined,
    // cited at this method's call sites). "" if `arrivals` is empty (no
    // modal needed). Shared by both arrival-list slots in
    // beginHalfModalSequence -- one string-building pass, not two copies.
    std::string buildArrivalMessage(const std::vector<ArrivalInfo>& arrivals) const;
    // Pops modalQueue_'s front message into a freshly wood-styled
    // turnModal_, or -- once the queue is empty -- runs the "every modal in
    // this half's sequence is done" tail (auto-select + camera-center).
    // Tracks arrivalModalMessage_ (the test seam) whenever the popped
    // message is an arrival one rather than the cached handover text.
    void openNextModal();

    // Task 12 (battlefield.md "Selection model"): right MouseDown -> hex hit-
    // test -> occupant selection, cycling the stack on a repeat right-click.
    // No-op on an empty hex (does NOT clear the current selection) and on a
    // pixelToHex() virtual/off-map result (col or row < 0 -- hex_geometry.h).
    void handleMapRightClick(int x, int y);
    // The message-strip hint for hovering (x,y) on the map, per
    // battlefield.md's verbatim table -- "" for contexts the oracle never
    // captured a string for (e.g. hovering your own single, unstacked unit).
    std::string mapHint(int x, int y) const;
    // Sword over the map, hand over HUD chrome -- battlefield.md "Scrolling &
    // cursor". Takes the caller's already-computed hudConsumed (hud_.
    // handleEvent's own bottomBarRect()/minimap-rect containment check,
    // handleEvent's MouseMove branch) rather than re-testing the same rects
    // here -- one source of truth for "is (x,y) HUD chrome", not two.
    void updateCursor(AppContext&, bool overChrome) const;

    BattleModel model_;

    // Built in enter(); all borrowed by renderer_, which must not outlive
    // them (map_renderer.h's lifetime contract) — hence plain members here,
    // not locals, all owned by this screen for exactly as long as it lives.
    // (TileInfoTable is NOT among them: TileSet::load() copies it into its
    // own table_ rather than borrowing it, so it lives only as an enter()
    // local — see battle_screen.cpp.)
    TileSet tiles_;
    ModifierCells mods_;
    UnitSpriteSet sprites_;
    MapBitsSet mapBits_;
    // Default-constructed here; enter() replaces this with
    // UnitChromeSet::generate(ctx.palette.master()) once the live palette is
    // known (Item 2 — see map_renderer.h's own citation). Outline art is
    // real as of that fix; vpFlag() is a SEPARATE, still-unpinned gap
    // (source .lbm never identified) and stays nullopt regardless.
    UnitChromeSet chrome_;
    SpreadTable unitTypes_;
    std::optional<Camera> camera_;
    std::optional<MapRenderer> renderer_;
    bool assetsLoaded_ = false;

    // Task 11: the real HUD (dual unit panels, button strip + hints, minimap
    // window) -- see battle_hud.h for the geometry citations. Needs a live
    // Camera (viewport-rect math) so it only renders once camera_ is set.
    BattleHud hud_;

    // Stage 5 Task 13 fidelity fix: the turn-open modal is wood-styled in the
    // original (wood_style.h's own citation), not Win95 plain gray -- resolved
    // alongside ctx.style in enter() and handed to turnModal_ via setStyle().
    // A screen member (not a local): NoticeBox::setStyle borrows the pointer,
    // so it must outlive turnModal_ -- declared BEFORE turnModal_ so member
    // destruction order (reverse of declaration) tears turnModal_ down first.
    WoodStyle turnModalStyle_;
    std::unique_ptr<NoticeBox> turnModal_;
    std::string turnModalMessage_;
    // Messages still to show, built by beginHalfModalSequence() and drained
    // one at a time by openNextModal() (handleEvent's turnModal_ dismiss
    // branch calls it on every dismiss). Up to 3 entries per half
    // transition: the ending side's arrival modal, the handover modal, the
    // new side's arrival modal (any of the two arrival slots may be
    // absent). Empty queue = nothing left to show -> openNextModal() runs
    // the auto-select/camera-center tail instead of opening a modal.
    std::deque<std::string> modalQueue_;
    // Set by openNextModal() whenever the message it just opened ISN'T the
    // cached handover text (turnModalMessage_ already tracks that one) --
    // i.e. this is "the last ARRIVAL modal shown" (arrivalModalMessage()
    // test seam, above), readable before AND after that modal dismisses.
    // Empty until the first one ever shows; overwritten by a second arrival
    // modal in the same half-transition (the ending-side and new-side
    // arrival texts are never both needed simultaneously by a test -- each
    // is checked right when it becomes current, matching the existing
    // per-modal-step assertion pattern this file's tests already use).
    std::string arrivalModalMessage_;

    // Edge-scroll (update(dt)): last known mouse position from MouseMove
    // (-1,-1 = none yet, so a screen that never sees a MouseMove never edge-
    // scrolls), and the accumulator driving the placeholder cadence — see
    // battle_screen.cpp's update() for the UNPINNED-cadence citation
    // (input_EdgeScrollTick 004d2eb0's real throttle is a Prefs-scrollSpeed-
    // driven delay this port doesn't wire up yet).
    int mouseX_ = -1, mouseY_ = -1;
    double edgeScrollAccum_ = 0.0;
};

}  // namespace cwg2
