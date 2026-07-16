#pragma once

#include <functional>
#include <string>

#include "assets/indexed_image.h"
#include "shell/screen.h"
#include "ui/widget.h"  // Rect

namespace cwg2 {

// The four hover-captioned Command Tent hotspots (gameplay.md §4's live
// capture 43), left to right across the painted scene, plus kNone.
enum class TentHotspot { kNone, kReturn, kObjectives, kCasualty, kArmory };

// GamePhase::Battle overlay (owned by BattleScreen, NOT a ScreenManager phase):
// the mid-battle Command Tent (gameplay.md §4, phase 0x3d5, ui_CommandTentWndProc).
// A full-screen painted backdrop with four hover-captioned hotspots that route
// to the objectives report (the reused pre-battle BriefingScreen), the
// mid-battle casualty report, the Armory (DEFERRED -> a not-implemented notice,
// Andy's scope ruling), and back to the battle. Leaves the live BattleState
// intact underneath -- every route returns to the tent or the battle.
//
// Hotspot rects: menu.md's Task 4 pass was a BOUNDED DEAD END on a per-hotspot
// rect table (state_BuildPhaseControls' 0x3d5 case registers only ONE click
// area -- the shared bottom-right done button, id 0x367). So the four captioned
// rects are MEASURED from capture 43 (the Task 10.5 precedent for un-code-pinned
// rects), flagged for a Task 15 eyeball-refine pass; only doneButtonRect() is
// code-exact.
class CommandTentScreen : public Screen {
public:
    // `playerSide` (0=Confederate, 1=Union) selects the side-keyed backdrop art.
    explicit CommandTentScreen(int playerSide);

    // Route callbacks, wired by BattleScreen. Armory needs no callback -- it
    // shows a not-implemented notice via ctx.screens directly (Andy's ruling).
    void setOnReturn(std::function<void(AppContext&)> cb) { onReturn_ = std::move(cb); }
    void setOnObjectives(std::function<void(AppContext&)> cb) { onObjectives_ = std::move(cb); }
    void setOnCasualty(std::function<void(AppContext&)> cb) { onCasualty_ = std::move(cb); }

    GamePhase phase() const override { return GamePhase::Battle; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // --- Test seams ---
    // Which hotspot (if any) contains (x,y). doneButtonRect (the code-exact
    // 0x367 return button) also resolves to kReturn.
    static TentHotspot hitTest(int x, int y);
    static Rect hotspotRect(TentHotspot h);
    // The verbatim hover caption (gameplay.md §4 / menu.md), nullptr for kNone.
    static const char* hotspotCaption(TentHotspot h);
    // The side-keyed painted backdrop: CCOMMAND.LBM (Confederate) / UCOMMAND.LBM
    // (Union). NOTE: menu.md cites "cmdmap.lbm" from the decompile, but that
    // file is NOT in the shipped corpus; the side-keyed [C/U]COMMAND.LBM scenes
    // are what match capture 43 (Confederate flag) -- flagged, Task 15.
    static const char* backdropArtName(int side);
    // The code-exact shared 0x3d* "next/done" button (id 0x367, menu.md).
    static Rect doneButtonRect();

    // The hotspot the pointer is currently over (drives the hover caption).
    TentHotspot hovered() const { return hovered_; }
    // The port-status notice the Armory hotspot shows (Andy's deferral ruling).
    static const char* armoryNotice();

private:
    void route(AppContext& ctx, TentHotspot h);

    int side_;
    TentHotspot hovered_ = TentHotspot::kNone;
    std::function<void(AppContext&)> onReturn_;
    std::function<void(AppContext&)> onObjectives_;
    std::function<void(AppContext&)> onCasualty_;

    bool artLoaded_ = false;
    IndexedImage backdrop_;
};

}  // namespace cwg2
