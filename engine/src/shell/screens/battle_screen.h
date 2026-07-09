#pragma once

#include <memory>
#include <optional>
#include <string>

#include "assets/indexed_image.h"
#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/map_bits.h"
#include "battle/map_renderer.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "battle/unit_sprites.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "gamedata/tileinfo.h"
#include "shell/notice.h"
#include "shell/screen.h"

namespace cwg2 {

// TURNTIME.TXT-derived facts shared by every call site that needs them before
// (or independent of) a BattleScreen instance: ScenarioSelectScreen's START
// and main's --scenario flag both need the night flag to build BattleModel;
// BattleScreen::enter() itself needs the turn count for its opening modal.
// docs/formats/scf.md "ftime/ltime — resolved": both are 0-based row indices
// into the 29-row SPREAD/TURNTIME.TXT daily schedule; the night flag is the
// indexed row's second column == 1 (docs/formats/tileinfo.md "Sheet variant
// selection... current turn-schedule entry... field == 1"; re/notes/
// unitgfx.md Q3 "DAT_007d0d20[idx].(+0) != 1) — that flag is *night*").
bool turnScheduleIsNight(const GameDataPaths& paths, int scheduleIndex);

// Total turns in the battle: (ltime - ftime) + daySpan * g_NumTurns + 1
// (docs/formats/scf.md, loader constant 00470410), where g_NumTurns is
// TURNTIME.TXT's row count and daySpan is the calendar-day span between
// firstTurn and lastTurn. Verified against battlefield.md's captured
// "Turn 1 out of 48" for BULL1 (ftime=8, ltime=26, daySpan=1 day (July 21 ->
// July 22, 1861), g_NumTurns=29: (26-8) + 1*29 + 1 = 48) — see the corpus
// test in battle_screen_test.cpp.
int battleTurnCount(const GameDataPaths& paths, const ScenarioInfo& info);

// GamePhase::Battle (Stage 5 Task 10): the scrollable, keyboard-navigable
// battlefield. enter() builds the terrain/unit rendering stack (TileSet,
// UnitSpriteSet, MapBitsSet, ModifierCells, MapRenderer) from the model's
// ScenarioSet and opens on a turn-announcement modal (battlefield.md "The
// battle screen") that auto-selects the player's first at-start unit on
// dismiss. Task 11 fills the real HUD panels (this screen blits only the raw
// PANEL.LBM chrome, best-effort); Task 12 adds right-click selection.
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
    const Camera* camera() const { return camera_ ? &*camera_ : nullptr; }

private:
    // Index into model_.set.roster.units of the first roster-order unit that
    // is on model_.playerSide's side and on the map at battle start (hexId
    // != 99999 && arrivalTurn == 0) — nullopt if that side has no at-start
    // units. Shared by enter()'s immediate camera-centering and the post-
    // modal auto-select (battlefield.md: both act on the SAME unit).
    std::optional<int> findFirstPlayerUnit() const;
    void centerCameraOnFirstPlayerUnit();
    void selectFirstPlayerUnit();

    BattleModel model_;

    // Built in enter(); all borrowed by renderer_, which must not outlive
    // them (map_renderer.h's lifetime contract) — hence plain members here,
    // not locals, all owned by this screen for exactly as long as it lives.
    TileInfoTable tileInfo_;
    TileSet tiles_;
    ModifierCells mods_;
    UnitSpriteSet sprites_;
    MapBitsSet mapBits_;
    // No load() yet (the outline/VP-flag sheet .lbm is unpinned, DAT_005f4e90,
    // Task 13) — default-constructed placeholder; UnitChromeSet::outline()/
    // vpFlag() return nullopt with no sheet, so outlines/VP flags are simply
    // absent until Task 13. Expected, documented in unit_chrome's own header
    // (battle/map_renderer.h).
    UnitChromeSet chrome_;
    SpreadTable unitTypes_;
    std::optional<Camera> camera_;
    std::optional<MapRenderer> renderer_;
    bool assetsLoaded_ = false;

    // Raw HUD background (PANEL.LBM, unitgfx.md Q6 "Info/command panel
    // chrome") blitted colorKey0 over the rendered map so the screen reads
    // as more than a bare map ahead of Task 11's real panels. Best-effort:
    // a missing/failed load just means no chrome, never a blocked screen.
    IndexedImage hudBackground_;
    bool hudBackgroundLoaded_ = false;

    std::unique_ptr<NoticeBox> turnModal_;
    std::string turnModalMessage_;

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
