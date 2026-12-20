#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "platform/framebuffer.h"  // Color
#include "ui/widget.h"

namespace cwg2 {

class FontAtlas;

// The battle screen's top drop-down menu strip -- menu.md's MENU resource 102
// (normal-play battle bar), the live tree state_ProcessMenuCommand (004d03b0)
// dispatches. Labels, accelerators, separators and [CHECKED] markers are
// VERBATIM from that resource; command ids are the same `case` ids the
// original's switch uses (menu_cmd below).
//
// A WidgetGroup-family widget: BattleScreen owns one, drives it through the
// Widget event/render interface, and toggles its visibility from the HUD's
// "Toggle the Menu Bar" button (battlefield.md's FUN_004d2d10 role). Chrome is
// a FLAT-WHITE Windows menu strip (gameplay.md §10 / oracle capture 30), NOT
// the shell's gray 3D panel -- so the bar resolves its OWN few palette indices
// (resolve(), like WoodStyle/Win95Style do) and draws them directly rather than
// borrowing WidgetStyle's drawPanel/drawSelectionBar. render()'s WidgetStyle
// argument is accepted for the Widget interface but deliberately unused.
//
// Every entry is GREYED (inert) until BattleScreen calls setEnabled() for the
// commands it can actually service this stage; a click on a greyed item is
// consumed but dispatches nothing (honest deferral, not a fake action).

// state_ProcessMenuCommand (004d03b0) case ids for the entries this port wires
// live. The rest of menu 102's ids live only in buildBattleMenu102()'s tree
// (greyed) -- named here only for the wired dispatch switch in BattleScreen.
namespace menu_cmd {
constexpr int kNew = 0x9c47;                  // File > New (40007)
constexpr int kSaveGame = 0x9c45;             // File > Save Game (40005) -- Stage 9 T4
constexpr int kSaveAs = 0x9ccf;               // File > Save As (40143) -- Stage 9 T4
constexpr int kLoadGame = 0x9c46;             // File > Load Saved Game (40006) -- Stage 9 T4
constexpr int kOptions = 0x9cd5;              // File > Options (40149)
constexpr int kExit = 0x9c41;                 // File > Exit (40001)
constexpr int kEndTurn = 0x9c96;              // Game Controls > End Turn (40086)
constexpr int kSelectNextUnit = 0x9c77;       // Game Controls > Select Next Unit (40055) -- Stage 45
constexpr int kSelectPreviousUnit = 0x9c78;   // Game Controls > Select Previous Unit (40056)
constexpr int kCenterOnUnit = 0x9c8c;         // Game Controls > Center on Current Unit (40076)
constexpr int kReassignCommander = 0x9c9f;   // Re-Assign Division Commanders (40095)
constexpr int kSkipUnit = 0x9c9e;             // Game Controls > Skip Unit (40094)
constexpr int kDigIn = 0x9c97;                // Game Controls > Dig In (40087) -- Stage 54, #273
constexpr int kRestAndResupply = 0x9c98;      // Game Controls > Rest and Resupply Current Unit (40088)
constexpr int kChangeFormation = 0x9c99;      // Game Controls > Change Formation (40089)
constexpr int kGrid = 0x9c48;
constexpr int kOverview = 0x9c55;
constexpr int kTimesDefended = 0x9cd7;
constexpr int kRangeGrayout = 0x9c76;
constexpr int kZoom = 0x9cc4;                 // Display > Zoom In/Out (40132)
constexpr int kShowVpLocations = 0x9cda;      // Display > Show Victory Point Locations (40154)
// 00455ff0, in BattleModel::Highlight / accelerator order.
inline constexpr std::array kHighlights = {kShowVpLocations, 0x9cee, 0x9cef, 0x9cf0, 0x9cf1, 0x9cf2};
constexpr int kCommandTent = 0x9c74;          // Officer's Reports > Command Tent (40052)
constexpr int kCasualtyReport = 0x9c95;       // Officer's Reports > Casualty Report (40085)
constexpr int kReinforcementsReport = 0x9ca0; // Officer's Reports > Reinforcements Report (40096)
constexpr int kObjectivesReport = 0x9ca1;     // Officer's Reports > Objectives Report (40097)
constexpr int kWeaponPurchase = 0x9cd8;       // Officer's Reports > Weapon Purchase Screen (40152) -- Stage 42
constexpr int kHospitalReport = 0x9cd9;       // Officer's Reports > Hospital Report (40153) -- Stage 51
}  // namespace menu_cmd

// One dropdown row. kSeparator rows carry no label/command (menu.md's `---`).
struct MenuEntry {
    enum Kind { kItem, kSeparator } kind = kItem;
    std::string label;   // verbatim menu.md label ("New", "End Turn", ...)
    std::string accel;   // verbatim accelerator ("Ctrl-N", "F2", ...) or ""
    int command = 0;     // state_ProcessMenuCommand id, 0 for separators
    bool checkable = false;  // menu.md [CHECKED]-capable item

    static MenuEntry item(std::string label, std::string accel, int cmd, bool checkable = false) {
        return {kItem, std::move(label), std::move(accel), cmd, checkable};
    }
    static MenuEntry sep() { return {kSeparator, "", "", 0, false}; }
};

// One top-level column ("File", "Game Controls", ...). `title[0]` is the
// accelerator letter gameplay.md §10 shows underlined (F/G/D/O/R/H).
struct MenuColumn {
    std::string title;
    std::vector<MenuEntry> entries;
};

// The verbatim menu-102 tree (all entries greyed; caller enables the wired
// ones). Free function so tests can assert the pinned structure directly.
std::vector<MenuColumn> buildBattleMenu102();

class MenuBar : public Widget {
public:
    MenuBar();

    // Strip height in pixels; battle content shifts down by this while the bar
    // is visible (the -SM_CYMENU / DAT_005f4de8 mechanism, menu.md/battlefield.md).
    static constexpr int kHeight = 18;

    // Measures header/dropdown rects against `font`. Must be called once (after
    // a font is available) before handleEvent/render hit-test or draw anything;
    // BattleScreen calls it in enter(). Re-callable if the font ever changes.
    void layout(const FontAtlas& font);

    // Resolves the strip's own chrome indices against the live battle palette
    // (nearestIndex, the same way WoodStyle/Win95Style resolve). The bar is a
    // FLAT WHITE Windows menu strip with black ink in the oracle (gameplay.md
    // §10 / capture 30), not the shell's gray 3D panel -- so MenuBar owns its
    // few indices rather than borrowing WidgetStyle's. Call in enter() once the
    // battle palette is installed. Until called, every index is 0 (draws blank,
    // same unresolved-style contract Win95Style documents).
    void resolve(const std::array<Color, 256>& palette);

    // The HUD "Toggle the Menu Bar" button flips this. Hiding the bar also
    // closes any open dropdown.
    void setVisible(bool v);
    bool barVisible() const { return barVisible_; }
    bool menuOpen() const { return openColumn_ >= 0; }
    int openColumn() const { return openColumn_; }  // -1 = none

    // Marks a command wired (clickable) or greyed (inert). Default: greyed.
    void setEnabled(int command, bool enabled);
    bool enabled(int command) const;
    // Checkable-item tick state (Display > Show ...). BattleScreen owns the
    // real toggle flag and mirrors it here so the tick reflects one source.
    void setChecked(int command, bool checked);
    bool checked(int command) const;

    // A wired item was clicked since the last call -- its command id, cleared
    // on read. BattleScreen polls this after handleEvent to dispatch with the
    // AppContext in hand (the widget stays AppContext-free). Greyed items never
    // set it.
    std::optional<int> consumeCommand();

    // Widget interface. handleEvent consumes bar/dropdown clicks (and, while a
    // dropdown is open, a click-away that closes it); it returns false for
    // events that miss the bar entirely when nothing is open, so the battle map
    // still sees them.
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const override;

    // --- Test seams ---
    const std::vector<MenuColumn>& columns() const { return columns_; }
    Rect headerRect(int col) const;              // {} if out of range / no layout
    Rect dropdownRect(int col) const;            // the open-menu panel for `col`
    Rect entryRect(int col, int entry) const;    // one dropdown row's clickable rect
    int hoveredEntry() const { return hoveredEntry_; }
    // Closes the open dropdown, if any (WM_CANCELMODE ends a Win32 menu loop).
    void closeMenu();

private:
    // Index of the entry in columns_[openColumn_] the point is over, or -1.
    int entryAt(int col, int px, int py) const;

    std::vector<MenuColumn> columns_;
    // Wired/checked sets keyed by command id (menu 102 ids are unique).
    std::vector<int> enabled_;
    std::vector<int> checked_;

    bool barVisible_ = false;
    int openColumn_ = -1;
    int hoveredHeader_ = -1;
    int hoveredEntry_ = -1;
    std::optional<int> pending_;

    // Cached geometry (layout()); parallel to columns_.
    bool laidOut_ = false;
    int height_ = kHeight;
    std::vector<Rect> headerRects_;
    std::vector<Rect> dropdownRects_;
    std::vector<std::vector<Rect>> entryRects_;  // per column, per entry

    // Resolved chrome (resolve()): white face, black ink, gray disabled ink /
    // separator / border line, and the navy hover bar + white hover ink.
    uint8_t face_ = 0, ink_ = 0, line_ = 0, hiBar_ = 0, hiInk_ = 0;
};

}  // namespace cwg2
