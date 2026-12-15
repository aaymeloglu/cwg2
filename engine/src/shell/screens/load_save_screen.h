#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "shell/confirm_modal.h"
#include "shell/save_file.h"  // SaveGame -- Save mode's pending write (Stage 9 T4)
#include "shell/screen.h"
#include "shell/ui_widget_list.h"
#include "shell/screens/list_skins.h"  // WoodListSkin
#include "ui/editbox.h"
#include "ui/listbox.h"
#include "ui/widget.h"  // Rect

namespace cwg2 {

// Control ids for the three embossed plates along the bottom of the panel. Kept
// 1-based so 0/out-of-range reads back as an empty buttonRect(). Also what the
// tests use to synthesize button clicks.
enum LoadSaveButtonId {
    kDeleteButton = 1,
    kBackButton,
    kLoadButton,
};

// GamePhase::LoadSaveShell — the in-engine "Load a Game" WOOD PANEL drawn over
// the main-menu art (re/notes/shellflow.md row 8; ui_LoadSaveWndProc 004d4580 /
// ui_LoadSaveCreate 004d51d0, a 640x440 LoadSaveClass window, NOT a DLGTEMPLATE
// and NOT parchment). Two entry shapes (Stage 9 T4): the main menu's LOAD
// SAVED GAME button reaches it as a real phase (Back/Escape route to
// previousPhase(), == MainMenu in that flow, via dismiss()'s default path);
// BattleScreen's Save/Save As/Load routes construct it directly as their own
// `overlay_` instead (setOnDismiss() redirects dismiss() to close that
// overlay -- see the constructor-adjacent citations below for why a save
// can't go through a real phase transition).
//
// Art note: the panel overlays TITLE.LBM (the menu background). The wood/gold
// chrome lives baked in STARTJ.LBM — but STARTJ's palette differs wholesale from
// TITLE.LBM's (204/256 entries; the original remaps via WinG at composite time,
// which our 8-bit blitter does not), so those sprites cannot be composited over
// the menu under one master palette. The port therefore DRAWS the wood panel,
// gold name field, gold list well, scrollbar thumb, and button plates
// procedurally, in colours resolved by nearest-index against the live TITLE
// palette (which, being the warm burning-city art, carries good wood/gold/ink
// matches). Compositing the real STARTJ plates via a palette remap is a Task 22
// fidelity call. Text (title, list rows, name field, labels) is always drawn.
//
// Scope: Stage 9 Task 4 -- real Load/Delete/Save, in two modes (see `mode()`
// below). Lists `ctx.userSaveDir` (`shell/prefs.h`'s own citation on why this
// is deliberately NOT `ctx.paths.saveDir()`, the gitignored corpus tree).
class LoadSaveShellScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::LoadSaveShell; }
    void enter(AppContext&) override;
    void update(AppContext&, double dtSeconds) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;
    bool wantsPaletteCycle() const override { return false; }

    // --- Geometry (single source of truth for build, render, and tests) ---
    static Rect panelRect();
    static Rect nameFieldRect();
    static Rect wellRect();
    static Rect buttonRect(int id);  // kDeleteButton/kBackButton/kLoadButton; else empty

    // Stage 9 Task 4: which mode enter() picked up from
    // `ctx.pendingLoadSaveMode`. Load (the pre-existing main-menu entry: list
    // + Load/Delete/Back) or Save (entered from the battle menu: list +
    // Save/Delete/Back, name field pre-filled from `ctx.pendingSaveName`).
    // The THIRD button (kLoadButton's id -- the geometry/enum name is kept
    // for the least churn on an already-verbatim rect table; its LABEL and
    // behavior switch with this mode) reads "Load" or "Save" accordingly.
    LoadSaveShellMode mode() const { return mode_; }

    // Stage 9 Task 4: the battle-menu Save/Save As routes own this screen as
    // a `BattleScreen::overlay_` (constructed directly, not via a phase
    // transition -- see `battle_screen.cpp`'s own citation on why a save
    // needs the live battle to survive underneath). The caller supplies an
    // ALREADY-BUILT `SaveGame` (everything but `displayName`, which THIS
    // screen fills from the chosen name) since this screen has no
    // `BattleModel`/RNG access of its own and, used standalone from the main
    // menu, none exists to read. Save mode with no pending SaveGame (the
    // main-menu route never calls this) refuses with a notice rather than
    // writing a bogus file -- see doSave()'s own citation.
    void setPendingSaveGame(SaveGame sg) { pendingSave_ = std::move(sg); }

    // Stage 9 Task 4: when set, Back/Escape and a successful Save call this
    // INSTEAD of `ctx.screens->requestPhase(ctx.screens->previousPhase())` --
    // the overlay usage above must close the OVERLAY (BattleScreen's own
    // `pendingOverlay_ = kClose`, the SAME return lane
    // Command Tent/Report use), not change ScreenManager's real current
    // phase, which is still Battle underneath. Unset (nullptr) for the
    // main-menu LOAD SAVED GAME entry -- the ORIGINAL, only route that
    // existed before this task -- which keeps the pre-existing
    // previousPhase() behavior verbatim.
    void setOnDismiss(std::function<void(AppContext&)> cb) { onDismiss_ = std::move(cb); }

    // Stage 9 Task 4: the name a Save-mode write last succeeded under, ""
    // until one has. The battle-menu caller reads this from its own
    // onDismiss callback (before the overlay closes) to update its own
    // `currentSaveName_` -- this screen has no reason to know that field
    // exists, so it just reports what IT did.
    const std::string& lastSavedName() const { return lastSavedName_; }

    // --- Test seams -------------------------------------------------------
    int saveCount() const { return static_cast<int>(saves_.size()); }
    const std::vector<std::string>& saves() const { return saves_; }
    int selectedRow() const { return list_.selected(); }  // -1 = nothing selected
    const std::string& nameText() const { return nameField_.text(); }
    int topRow() const { return list_.topIndex(); }  // first visible row (scroll offset)
    // Load mode: is the Load/Enter action live? Requires a selection. Always
    // false outside Load mode -- Save mode has its own saveEnabled() below,
    // deliberately not folded into one dual-meaning accessor (a stray call
    // in the wrong mode fails safe instead of silently meaning something
    // else).
    bool loadEnabled() const { return mode_ == LoadSaveShellMode::kLoad && list_.selected() >= 0; }
    // Save mode: is the Save/Enter action live? A non-empty name is enough
    // -- no selection required, since typing a brand-new name is the normal
    // Save As path (selecting an existing row is just a convenient way to
    // overwrite one, list_.onSelect's own existing fill-the-name-field
    // behavior already covers that).
    bool saveEnabled() const {
        return mode_ == LoadSaveShellMode::kSave && !nameField_.text().empty();
    }
    // Delete is live only with a selection, in EITHER mode -- deleting a
    // stale save before overwriting it is a reasonable thing to do from Save
    // mode too.
    bool deleteEnabled() const { return list_.selected() >= 0; }
    bool deleteConfirmOpen() const { return deleteConfirm_ != nullptr; }
    const ConfirmModal* deleteConfirm() const { return deleteConfirm_.get(); }

private:
    void listSaves(AppContext&);        // scan ctx.userSaveDir for *.SAV stems
    void resolveColors(AppContext&);    // nearest-index the wood/gold/ink set
    void dismiss(AppContext&);          // Back/Escape/post-save "return to caller"
    void primaryAction(AppContext&);    // the third button / Enter: Load or Save
    void doLoad(AppContext&, const std::string& name);
    void doSave(AppContext&);
    void openDeleteConfirm(AppContext&);
    void doDelete(AppContext&, const std::string& name);

    IndexedImage backdrop_;  // TITLE.LBM (menu art this panel overlays)
    bool artLoaded_ = false;

    std::vector<std::string> saves_;  // save-file stems, sorted, de-duplicated
    UiWidgetList widgets_;  // plates in LoadSaveButtonId order, then the save list
    ListBox list_{Rect{}};            // the save-list well (wood-skinned)
    std::optional<WoodListSkin> listSkin_;  // built in enter() (needs palette)
    EditBox nameField_{Rect{}};       // name field model + input; owns the caret

    LoadSaveShellMode mode_ = LoadSaveShellMode::kLoad;
    std::optional<SaveGame> pendingSave_;  // Save mode's caller-supplied bundle
    std::string lastSavedName_;            // "" until a Save-mode write succeeds
    std::function<void(AppContext&)> onDismiss_;  // see setOnDismiss()'s own citation

    // Delete confirm: own port text (no oracle string exists for this --
    // Decision 2's own citation, save/load is a native-first port feature
    // with no original dialog to transcribe), same ConfirmModal widget/
    // Yes-Right,No-Left contract BattleScreen's abort-game confirm uses.
    // Resolves against the DEFAULT style (ctx.style, already resolved in
    // enter()) -- unlike BattleScreen's wood-styled modals, this screen has
    // no separate WoodStyle member to lend it.
    std::unique_ptr<ConfirmModal> deleteConfirm_;
    std::string pendingDeleteName_;  // stashed at open time; applied on Yes

    // Chrome colours, resolved once in enter() against the live master palette.
    uint8_t cWoodDark_ = 0, cWoodMid_ = 0, cWoodLite_ = 0;
    uint8_t cGold_ = 0, cGoldLite_ = 0, cGoldDark_ = 0;
    uint8_t cInk_ = 0, cCream_ = 0, cSel_ = 0;
};

}  // namespace cwg2
