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
// Identified by ASCII-rendering every frame to scratch (2026-07-08): frame 40
// is the pointing HAND (a thin index-finger stem that widens into a fist, with
// gaps between the fingers); frame 12 is the cavalry SABRE (a broad blade with
// the diagnostic curved guard swooping below). Frame 0 — which cursor_test
// pins as the default up-left arrow — and its colour variants are the big
// chunky pointer, NOT a sword. shellflow.md row 9: HAND is the menu default,
// SWORD appears while hovering a menu button.
constexpr int kCursorHand = 40;
constexpr int kCursorSword = 12;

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
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // Screen-space plate rect for a MenuButtonId. Single source of truth for
    // both buildButtons() and the tests (which click a button by firing a
    // down+up at its centre). Ids outside 1..6 return an empty rect.
    static Rect buttonRect(int id);

private:
    void buildButtons(AppContext&);
    void updateCursor(AppContext&, int x, int y);

    AppContext* ctx_ = nullptr;   // set at enter(); button callbacks route through it
    IndexedImage art_;
    bool artLoaded_ = false;
    WidgetGroup buttons_;
    std::vector<Widget*> hitButtons_;  // all six, for the hover hit-test
};

}  // namespace cwg2
