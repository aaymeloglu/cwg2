#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "shell/screen.h"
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
// and NOT parchment). Reached by LOAD SAVED GAME on the main menu, so Back /
// Escape return to previousPhase() (== MainMenu in the shipped flow).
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
// Scope: Stage 4 SHELL — the screen is NAVIGABLE (the list renders from the save
// dir, buttons respond) but Load/Delete only raise a Stage 8 boundary notice; no
// file I/O beyond LISTING saveDir() for *.SAV files (the shipped save filter,
// "Save Games(*.sav)"; the two TUTOR* tutorial saves live there).
class LoadSaveShellScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::LoadSaveShell; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;
    bool wantsPaletteCycle() const override { return false; }

    // --- Geometry (single source of truth for build, render, and tests) ---
    static Rect panelRect();
    static Rect nameFieldRect();
    static Rect wellRect();
    static Rect buttonRect(int id);  // kDeleteButton/kBackButton/kLoadButton; else empty

    // --- Test seams -------------------------------------------------------
    int saveCount() const { return static_cast<int>(saves_.size()); }
    const std::vector<std::string>& saves() const { return saves_; }
    int selectedRow() const { return list_.selected(); }  // -1 = nothing selected
    const std::string& nameText() const { return nameField_.text(); }
    int topRow() const { return list_.topIndex(); }  // first visible row (scroll offset)
    // Delete/Load are live only with a selection (an empty list has none).
    bool loadEnabled() const { return list_.selected() >= 0; }
    bool deleteEnabled() const { return list_.selected() >= 0; }

private:
    void listSaves(AppContext&);        // scan saveDir() for *.SAV stems
    void resolveColors(AppContext&);    // nearest-index the wood/gold/ink set
    void onClick(AppContext&, int x, int y);
    void boundaryNotice(AppContext&);   // the shared Stage 8 notice

    IndexedImage backdrop_;  // TITLE.LBM (menu art this panel overlays)
    bool artLoaded_ = false;

    std::vector<std::string> saves_;  // save-file stems, sorted, de-duplicated
    ListBox list_{Rect{}};            // the save-list well (wood-skinned)
    std::optional<WoodListSkin> listSkin_;  // built in enter() (needs palette)
    EditBox nameField_{Rect{}};       // name field model + input; owns the caret

    // Chrome colours, resolved once in enter() against the live master palette.
    uint8_t cWoodDark_ = 0, cWoodMid_ = 0, cWoodLite_ = 0;
    uint8_t cGold_ = 0, cGoldLite_ = 0, cGoldDark_ = 0;
    uint8_t cInk_ = 0, cCream_ = 0, cSel_ = 0;
};

}  // namespace cwg2
