#pragma once

#include <vector>

#include "assets/indexed_image.h"
#include "shell/screen.h"
#include "ui/widget.h"

namespace cwg2 {

// Control ids for the six main-menu buttons, in reading order (row-major: the
// top row left-to-right, then the bottom row). Used as the WidgetGroup ids and
// as the argument to buttonRect() so tests can synthesize clicks by id.
enum MenuButtonId {
    kBtnLoadSavedGame = 1,
    kBtnCampaigns,
    kBtnBattles,
    kBtnMultiPlayer,
    kBtnEditor,
    kBtnQuit,
};

// Cursor frame indices into the 46-frame MOUSE02.LBM sheet (see ui/cursor.h).
// Identified by decoding each frame to a colour PNG through the sheet palette
// (2026-07-08): frame 0 is the gauntleted pointing HAND (the armoured hand
// cursor_test also pins as the default, its tip index 111 at cell (0,0)); frame
// 1 is the cavalry SABRE (a thin diagonal blade with a gold hilt). The sheet
// pairs the two by parity — even = hand tint, odd = sword tint — so 0/1 are the
// resting/hover pair under any reading; the id→frame authority if a specific
// tint is ever needed is g_CursorShapeDefs (input_DefineCursorShape 0044f7d0).
// (Frames 12/13 are a wagon and 40/41 a paint palette + brush — editor/other
// icons, NOT shell cursors.) shellflow.md row 9: HAND is the menu default,
// SWORD appears while hovering a menu button.
constexpr int kCursorHand = 0;
constexpr int kCursorSword = 1;

// The shell hub: the TITLE.LBM burning-city painting overlaid with six buttons
// in two rows of three across the lower third (shellflow.md row 3 / the
// CAPTURE RESCOPE block). Reached from the credits via
// state_ChangePhase(0x3d6); the original's 0x3d6 handler is 004dcee0, which
// loads titlebut.lbm / titlesel.lbm (re/export/strings.txt), so GamePhase::
// MainMenu ↔ g_CurrentPhase 0x3d6. Routing: BATTLES → ScenarioSelect,
// CAMPAIGNS → CampaignSelect, LOAD SAVED GAME → LoadSaveShell, QUIT / Escape →
// quit; MULTI PLAYER and EDITOR are shown disabled (out of scope, per the plan).
class MainMenuScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::MainMenu; }
    void enter(AppContext&) override;
    // Resets the sprite cursor to the hand on the way out: a routing click always
    // fires while the sword is armed (the pointer is over the button), so without
    // this the sword would leak into the next screen. The select screens default
    // to the hand (shellflow.md row 9). This is a courtesy for screens that don't
    // yet set their own cursor; the owning contract is Screen::enter() (screen.h)
    // — each screen sets its own cursor default and must not rely on the previous.
    void exit(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // Screen-space plate rect for a MenuButtonId. Single source of truth for
    // both buildButtons() and the tests (which click a button by firing a
    // down+up at its centre). Ids outside 1..6 return an empty rect.
    static Rect buttonRect(int id);

private:
    void buildButtons();
    void updateCursor(AppContext&, int x, int y);

    AppContext* ctx_ = nullptr;   // set at enter(); button callbacks route through it
    IndexedImage art_;
    bool artLoaded_ = false;
    WidgetGroup buttons_;
    std::vector<Widget*> hitButtons_;  // all six, for the hover hit-test
};

}  // namespace cwg2
