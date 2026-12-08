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

// Cursor frames of the 46-frame MOUSE02.LBM sheet (see ui/cursor.h). The 0x3d6 case of
// state_BuildPhaseControls (0043d060) registers the six button rects as cursor id 10 and the
// whole screen as id 9; input_LoadCursors (0044f3f0) maps id 9 to frame 8 and id 10 to frame 9.
// The sheet pairs frames by parity (even = gauntlet, odd = sabre), and each pair is drawn for one
// screen's palette: through TITLE.LBM's palette frames 8/9 are a clean gauntlet and sabre, while
// frame 0 is a garbled gauntlet (re/export/stage46-evidence/cursor_frames_title.png, #214).
// shellflow.md row 9: the gauntlet is the menu default, the sabre shows over a menu button.
constexpr int kCursorHand = 8;
constexpr int kCursorSword = 9;
// Cursor id 0 (frame 0), the hand every other screen starts from; exit() restores it.
constexpr int kCursorDefault = 0;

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
    // Resets the sprite cursor to kCursorDefault on the way out: a routing click
    // always fires while the sword is armed (the pointer is over the button), and
    // the menu's own frames are drawn for TITLE.LBM's palette, so without this
    // they would leak into the next screen. The select screens default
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
