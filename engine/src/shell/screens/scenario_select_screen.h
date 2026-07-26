#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "shell/screen.h"
#include "shell/screens/list_skins.h"  // ParchmentListSkin
#include "shell/screens/select_common.h"  // ArmySide, PlateButtonId, parchment::*
#include "ui/listbox.h"
#include "ui/widget.h"  // Rect

namespace cwg2 {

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
    // Bottom plate rect for a PlateButtonId; empty for ids outside 1..3.
    static Rect buttonRect(int id);

    // --- Test seams ---
    int historicalCount() const { return static_cast<int>(historical_.size()); }
    int alternateCount() const { return static_cast<int>(alternate_.size()); }
    int selectedRow() const { return activeList().selected(); }  // -1 = nothing selected
    bool selectionIsHistorical() const { return selectedHistorical_; }
    ArmySide side() const { return side_; }
    const std::string& statusText() const { return status_; }
    // First visible row of a well (its scroll offset); lets tests assert that a
    // selection scrolled into view without reaching into rendering.
    int topRow(bool historical) const {
        return (historical ? histList_ : altList_).topIndex();
    }
    // The blurb the gold panel shows for the current selection (empty when
    // nothing is selected — the panel then shows the static welcome text).
    std::string selectedDescription() const {
        const int s = activeList().selected();
        const std::vector<std::string>& d = selectedHistorical_ ? histDesc_ : altDesc_;
        return (s >= 0 && s < static_cast<int>(d.size())) ? d[s] : std::string{};
    }
    // Whether the selected battle's .OVW thumbnail (S2) decoded successfully.
    bool ovwPreviewLoaded() const { return ovwPreviewLoaded_; }
    // Stage 7 Task 15: which lane this visit came from (screen.h's
    // AppContext::vsAiEntry citation), cached at enter() -- test seam so a
    // test can assert the seat-assignment decision without reaching into
    // the built BattleModel.
    bool vsAiForTest() const { return vsAi_; }

private:
    void updateStatus();
    // Route a click at (x,y): a well row, a flag, or a button.
    void onClick(AppContext&, int x, int y);
    // Best-effort load of the selected entry's .OVW map thumbnail (S2: shown
    // in the center column between the two wells only while something is
    // selected). Failure just leaves ovwPreviewLoaded_ false — a missing
    // .OVW must not block selection.
    void updateOvwPreview();
    // The list the selection currently lives in (selectedHistorical_ picks it;
    // it defaults to the historical list, so keyboard nav from no selection
    // lands there — the shipped behaviour).
    ListBox& activeList() { return selectedHistorical_ ? histList_ : altList_; }
    const ListBox& activeList() const {
        return selectedHistorical_ ? histList_ : altList_;
    }

    IndexedImage backdrop_;       // BACKDRP5.LBM
    IndexedImage atlas_;          // STARTJ.LBM
    bool artLoaded_ = false;

    std::vector<std::string> historical_;
    std::vector<std::string> alternate_;
    // Per-battle description blurbs, parallel to the lists above; shown in the
    // gold panel while that list's row is selected (FIX: description-update).
    std::vector<std::string> histDesc_;
    std::vector<std::string> altDesc_;
    // Per-battle .NSC manifest path, parallel to the lists above — Stage 5
    // Task 10: START needs the selected entry's manifest to loadScenarioSet;
    // listScenarios() already has it (ScenarioListEntry::manifestPath), this
    // just retains it instead of discarding it after building the display
    // strings.
    std::vector<std::filesystem::path> histPath_;
    std::vector<std::filesystem::path> altPath_;
    std::filesystem::path scenarioDir_;  // set in enter(); the .OVW lives next to the .NSC
    IndexedImage ovwPreview_;
    bool ovwPreviewLoaded_ = false;
    // Two skinned wells sharing one parchment skin (same geometry/colours). The
    // cross-list single selection — picking in one clears the other — is screen
    // logic wired through each list's onSelect (not the ListBox's job).
    ListBox histList_{Rect{}};
    ListBox altList_{Rect{}};
    std::optional<ParchmentListSkin> listSkin_;
    bool selectedHistorical_ = true;  // which list the selection lives in
    ArmySide side_ = ArmySide::None;
    std::string status_;
    // Stage 7 Task 15: latched from ctx.vsAiEntry at enter() (screen.h's own
    // citation) -- read once here rather than re-reading ctx on every click,
    // matching this screen's existing pattern of caching enter()-time state
    // (scenarioDir_, artLoaded_, ...) into members.
    bool vsAi_ = false;
};

}  // namespace cwg2
