#pragma once

#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "shell/screen.h"
#include "ui/widget.h"  // Rect

namespace cwg2 {

// The army the player commands, chosen by clicking one of the two flag pickers.
// None until the first flag click — START stays gated until a side is chosen.
enum class ArmySide { None, Confederate, Union };

// Control ids for the three embossed plates along the bottom. Used both as the
// buildButtons()/buttonRect() key and by the tests to synthesize clicks.
enum ScenSelectButtonId {
    kBtnOptions = 1,
    kBtnBack,
    kBtnStart,
};

// GamePhase::ScenarioSelect — the parchment battle-select screen (shellflow.md
// row 5, the first in-engine parchment panel). Two art files, both loaded by the
// original's select-screen setup FUN_004d76a0 at WM_CREATE of the 0x3e0/0x3e2
// phase window FUN_004d6cb0 (re/export/decomp; strings.txt pins the filenames):
//
//   BACKDRP5.LBM — the full-screen (640x480) parchment BACKGROUND. Baked into
//     it: the parchment texture, the two sepia drummer-boy etchings flanking the
//     instruction panel, the bridge etching (bottom-center battle-preview area),
//     and the dark status strip. The original blits it straight to the frame
//     buffer (FUN_004d6cb0 WM_PAINT copies 0x12c00 dwords = 640*480).
//   STARTJ.LBM — a 640x480 sprite ATLAS (transparent key = palette index 0,
//     bright green) laid out as a screen-position template: the two gold list
//     wells, the six army flags (3 Confederate + 3 US, faded->full = the
//     selection states), the gold instruction panel, and the embossed
//     OPTIONS/BACK/START plates all sit at (or, for the flags, are chosen from)
//     their on-screen coordinates. Verified by compositing the two LBMs against
//     re/oracle/04-battle-select.png.
//
// So the port blits BACKDRP5, composites the STARTJ subset this phase shows, and
// draws over it: the two list headings, the list TEXT + selection highlight +
// scrollbar thumb, the instruction paragraph, the button labels, and the status
// text. The lists come from listScenarios(ctx.paths) split on ScenarioInfo::
// historical (!=0 = HISTORICAL, ==0 = ALTERNATE; verified against the corpus —
// Gettysburg/Antietam/Bull Run are historical, their "Alt N" siblings are not).
// Cursor is the HAND everywhere on this screen, buttons included (row 9).
class ScenarioSelectScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::ScenarioSelect; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;
    bool wantsPaletteCycle() const override { return false; }

    // --- Geometry (single source of truth for build, render, and tests) ---
    // Full gold well rect (historical = left, alternate = right).
    static Rect wellRect(bool historical);
    // Screen rect of a flag picker (hit rect == blit slot).
    static Rect flagRectConfederate();
    static Rect flagRectUnion();
    // Bottom plate rect for a ScenSelectButtonId; empty for ids outside 1..3.
    static Rect buttonRect(int id);

    // --- Test seams ---
    int historicalCount() const { return static_cast<int>(historical_.size()); }
    int alternateCount() const { return static_cast<int>(alternate_.size()); }
    int selectedRow() const { return selectedRow_; }  // -1 = nothing selected
    bool selectionIsHistorical() const { return selectedHistorical_; }
    ArmySide side() const { return side_; }
    const std::string& statusText() const { return status_; }
    // First visible row of a well (its scroll offset); lets tests assert that a
    // selection scrolled into view without reaching into rendering.
    int topRow(bool historical) const { return historical ? topHist_ : topAlt_; }

private:
    // Rows that fit in a well's interior (well height minus the gold frame).
    static int visibleRows();
    // Move the single selection to (historical?, row), clamp, scroll it into
    // view, refresh the status line. row<0 clears the selection.
    void select(bool historical, int row);
    void updateStatus();
    // Route a click at (x,y): a well row, a flag, or a button. Returns handled.
    void onClick(AppContext&, int x, int y);

    IndexedImage backdrop_;       // BACKDRP5.LBM
    IndexedImage atlas_;          // STARTJ.LBM
    bool artLoaded_ = false;

    std::vector<std::string> historical_;
    std::vector<std::string> alternate_;
    bool selectedHistorical_ = true;  // which list the selection lives in
    int selectedRow_ = -1;            // index within that list, or -1
    int topHist_ = 0;                 // first visible row of each list
    int topAlt_ = 0;
    ArmySide side_ = ArmySide::None;
    std::string status_;
};

}  // namespace cwg2
