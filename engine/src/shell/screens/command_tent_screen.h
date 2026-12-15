#pragma once

#include <functional>
#include <string>

#include "assets/indexed_image.h"
#include "shell/screen.h"
#include "shell/ui_widget_list.h"

namespace cwg2 {

// The four measured Command Tent hotspots (gameplay.md §4's live
// capture 43), left to right across the painted scene, plus the report mask from 004fe490.
enum class TentHotspot { kNone, kReturn, kObjectives, kCasualty, kArmory, kReinforcements };

// GamePhase::Battle overlay (owned by BattleScreen, NOT a ScreenManager phase):
// the mid-battle Command Tent (gameplay.md §4, phase 0x3d2, ui_CommandTentWndProc).
// A full-screen painted backdrop with five hover-captioned hotspots that route
// to the objectives report (the reused pre-battle BriefingScreen), the
// casualty and reinforcement reports, the view-only Armory (Stage 42), and back to the
// battle. Leaves the live BattleState intact underneath -- every route returns
// to the tent or the battle.
//
// Hotspot rects are measured from capture 43; the original painted tent
// uses a color-map hit test (00448e40). Rectangles serve as a missing-mask
// fallback. The shared done-button shortcut remains. Caption rendering follows
// the independently recovered message-window path (menu.md).
class CommandTentScreen : public Screen {
public:
    // `side` (0=Confederate, 1=Union), the current player's, selects the side-keyed art and tune.
    explicit CommandTentScreen(int side);
    int side() const { return side_; }

    // Route callbacks, wired by BattleScreen.
    void setOnReturn(std::function<void(AppContext&)> cb) { onReturn_ = std::move(cb); }
    void setOnObjectives(std::function<void(AppContext&)> cb) { onObjectives_ = std::move(cb); }
    void setOnCasualty(std::function<void(AppContext&)> cb) { onCasualty_ = std::move(cb); }
    void setOnReinforcements(std::function<void(AppContext&)> cb) { onReinforcements_ = std::move(cb); }
    // Stage 42: ui_CommandTentIdleHandler 004caeb0 case 0x69 sets [0x4fe46c] = [0x4fe538] = 1 and enters
    // 0x3da with no gate (pins-armory-screen.md §6.2).
    void setOnArmory(std::function<void(AppContext&)> cb) { onArmory_ = std::move(cb); }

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
    // (Union).
    // ui_CommandTentIdleHandler (004caeb0) loads this painted phase-0x3d2
    // backdrop; cmdmap.lbm belongs to the separate phase-0x3d5 handler.
    static const char* backdropArtName(int side);
    // The tent's music: MUSIC.TXT id 4 for the Confederates, 3 for the Union.
    static const char* musicTrack(int side);
    // The code-exact shared 0x3d* "next/done" button (id 0x367, menu.md).
    static Rect doneButtonRect();

    // The hotspot the pointer is currently over (drives the hover caption).
    TentHotspot hovered() const { return hovered_; }

private:
    void updateCursor(AppContext&, bool active) const;
    int maskIndex(int x, int y) const;
    TentHotspot paintedHit(int x, int y) const;
    void route(AppContext& ctx, TentHotspot h);

    UiWidgetList widgets_;
    int side_;
    TentHotspot hovered_ = TentHotspot::kNone;
    std::function<void(AppContext&)> onReturn_;
    std::function<void(AppContext&)> onObjectives_;
    std::function<void(AppContext&)> onCasualty_;
    std::function<void(AppContext&)> onArmory_;

    std::function<void(AppContext&)> onReinforcements_;
    bool artLoaded_ = false;
    IndexedImage backdrop_, mask_;
};

}  // namespace cwg2
