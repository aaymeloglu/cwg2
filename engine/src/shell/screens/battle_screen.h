#pragma once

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
    // -> TurnController::endHalf() -> the new current side's turn-start
    // modal -> (if any reinforcements arrived) the combined arrival modal
    // -> auto-select + camera-center once every modal in the sequence has
    // been dismissed (handleEvent's turnModal_ branch drains the queue).
    void endTurn(AppContext& ctx);
    // Builds turnModalMessage_ for model_.state's CURRENT side/turn and
    // opens turnModal_; stages `result`'s arrivals (if any) into
    // pendingArrivalMessage_ for handleEvent to show right after this modal
    // dismisses. Shared by enter() (turn 1's opening modal, an
    // EndHalfResult{} default -- no arrivals possible before any half has
    // run) and endTurn() (every subsequent half).
    void openTurnStartModal(AppContext& ctx, const EndHalfResult& result);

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
    // Staged by openTurnStartModal() when TurnController::endHalf() placed
    // reinforcements this half; consumed (and cleared) by handleEvent's
    // turnModal_ dismiss branch, which opens it as turnModal_'s NEXT
    // message before falling through to auto-select. Empty = no arrival
    // modal queued. gameplay.md §6b's "one modal PER arriving formation" is
    // read here as ONE combined modal listing every arrival this half
    // (orders.md §5c's own note: Ghidra-ambiguous which reading is real;
    // the plan's amendment picks the combined one, cited at the build
    // site).
    std::string pendingArrivalMessage_;
    // Set from pendingArrivalMessage_ at the moment handleEvent actually
    // opens the arrival modal (arrivalModalMessage() test seam, above) --
    // pendingArrivalMessage_ itself is cleared right after, so this is the
    // only place the text survives for a test to read post-dismiss too.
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
