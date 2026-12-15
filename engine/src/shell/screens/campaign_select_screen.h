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

// GamePhase::CampaignSelect — the second parchment select screen (shellflow.md
// row 6). Same window + art as battle select (BACKDRP5.LBM parchment +
// STARTJ.LBM gold-chrome atlas), but ONE "CAMPAIGNS" list well on the left and a
// gold-framed campaign-overview PAINTING on the right instead of a second well.
//
// The painting is the selected campaign's .MRT (CampaignInfo.portrait), a
// full-screen IFF PBM whose content — gold frame, a parchment margin, and the
// art — sits in the top-left corner; the rest is the index-0 colour key. So the
// .MRT carries its OWN frame: the port draws no frame, it just blits the .MRT
// with the colour key at a fixed screen offset (kPaintingOrigin) that lands the
// baked frame in the painting area, top-aligned with the well. With nothing
// selected the screen shows DEFAULT.MRT — verified to be exactly the painting in
// re/oracle/05-campaign-select.png (whose campaign list read empty in that
// capture, so the shown art is the no-selection default, not a highlighted row).
//
// The .MRT palettes share BACKDRP5's parchment/chrome/text colours byte-for-byte
// and diverge only in the colour band the paintings use; render() rebases the
// master to BACKDRP5's palette and overlays that band from the current .MRT (see
// showPainting), so the painting shows true colour while the parchment, gold,
// text, and the port's own fills keep theirs.
//
// Phase pin: g_CurrentPhase 0x3e3 (campaign select; battle select is 0x3e1, main-menu jump table
// 004dd8f0, pins-screens §0). The same phase is also the BATTLE-CHOICE screen (ui_ChoiceWndProc
// 00459b30, picked by [0x4ed188], pins-screens §2.4): entered with ctx.campaign set and its
// pendingChoices non-empty, this screen opens in choice mode. That mode lists the tokens' .SCF full
// names sorted (0045a210, _strcmpi), shows the run's own .MRT and its side's flag, has START only
// (no OPTIONS, BACK or flag clicks), and START stages the picked stem (0045a550).
class CampaignSelectScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::CampaignSelect; }
    void enter(AppContext&) override;
    void update(AppContext&, double dtSeconds) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;
    bool wantsPaletteCycle() const override { return false; }

    // --- Geometry (single source of truth for build, render, and tests) ---
    static Rect wellRect();  // the single CAMPAIGNS well (left)
    static Rect flagRectConfederate();
    static Rect flagRectUnion();
    static Rect buttonRect(int id);  // PlateButtonId; empty for ids outside 1..3
    // The screen rect the .MRT's baked gold frame lands in (for tests/docs; the
    // painting is not drawn from this rect — the .MRT supplies its own frame).
    static Rect paintingFrame();

    // --- Test seams ---
    int campaignCount() const { return static_cast<int>(rowNames_.size()); }
    bool choiceMode() const { return choice_; }
    // The rows as listed (campaign or battle full names), and in choice mode the stem each row stages.
    const std::vector<std::string>& rowNames() const { return rowNames_; }
    const std::vector<std::string>& choiceStems() const { return choiceStems_; }
    int selectedRow() const { return list_.selected(); }  // -1 = nothing selected
    ArmySide side() const { return controls_.side(); }
    const std::string& statusText() const { return status_; }
    int topRow() const { return list_.topIndex(); }  // first visible row (scroll offset)
    // The blurb the gold panel shows for the current selection (empty when
    // nothing is selected — the panel then shows the static welcome text).
    std::string selectedDescription() const {
        const int s = list_.selected();
        return (s >= 0 && s < static_cast<int>(descriptions_.size()))
                   ? descriptions_[s] : std::string{};
    }
    // Dimensions of the painting currently shown (0x0 until an .MRT loads); lets
    // tests assert a selection actually decoded its overview art.
    int paintingWidth() const { return painting_.width; }
    int paintingHeight() const { return painting_.height; }

private:
    void updateStatus();
    // React to a selection change made through the ListBox (mouse or keyboard):
    // load the selected campaign's .MRT (or the default painting when cleared)
    // and refresh the status line. Polls list_.selected() against lastSel_ so it
    // fires once per change without a ctx-capturing ListBox callback.
    void syncSelection(AppContext&);
    // Load `mrtPath` into painting_ and rebase the palette to show it; on a load
    // failure keeps the previous painting and raises a notice.
    void showPainting(AppContext&, const std::filesystem::path& mrtPath);
    void start(AppContext&);
    void buildCampaignList(AppContext&);
    // Choice mode: one row per parked token, from its .SCF (00459f20), sorted by full name.
    void buildChoiceList(AppContext&);

    IndexedImage backdrop_;  // BACKDRP5.LBM (parchment master palette)
    IndexedImage atlas_;     // STARTJ.LBM (gold chrome, index-0 colour key)
    IndexedImage painting_;  // current campaign .MRT (or DEFAULT.MRT)
    bool artLoaded_ = false;
    // Palette indices the parchment/chrome/text and the port's own fills own;
    // showPainting() leaves these at BACKDRP5's colours and overlays only the
    // rest from the current .MRT. Built once in enter() from the loaded art.
    bool chromeIndex_[256] = {};

    bool choice_ = false;                              // battle-choice mode (see the class comment)
    std::vector<std::string> rowNames_;                // fullName, sorted
    std::vector<std::string> descriptions_;            // per-row blurb (parallel)
    std::vector<std::filesystem::path> mrtPaths_;      // sibling .MRT per campaign (select mode)
    std::vector<std::filesystem::path> cmpPaths_;      // the .CMP per campaign (select mode)
    std::vector<std::string> choiceStems_;             // the stem per row (choice mode)
    std::filesystem::path defaultMrt_;                 // DEFAULT.MRT (no selection)
    ListBox list_{Rect{}};                             // the CAMPAIGNS well (skinned)
    std::optional<ParchmentListSkin> listSkin_;        // built in enter() (needs palette)
    int lastSel_ = -1;                                 // last synced selection (poll seam)
    SelectControls controls_;
    std::string status_;
};

}  // namespace cwg2
