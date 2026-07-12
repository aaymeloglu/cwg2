#include "shell/screens/command_tent_screen.h"

#include <exception>

#include "assets/lbm.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Hotspot rects, MEASURED from capture 43 (43-command-tent.png) ---------
// Left-to-right across the painted scene, partitioning it into the four
// captioned regions gameplay.md §4 named. In 640x480 content pixels. The RE
// pass found no per-hotspot rect table (menu.md's 0x3d5 case registers only the
// shared done button, id 0x367 -- see the class comment), so these are
// hand-measured against capture 43 directly. Task 15 refined them: each was
// re-measured under a 40px game-coordinate grid overlaid on capture 43 and
// aligned to its figure group. Where they overlap, hitTest's return->
// objectives->casualty->armory priority resolves the seam.
//   return     = binocular officer on the chestnut horse (dominant fg-left group)
//   objectives = the bearded officer on the grey/white horse (center)
//   casualty   = the Confederate flag + the two mounted officers to its right
//   armory     = the cannon battery + crew at the right edge
constexpr Rect kReturnRect{20, 62, 230, 278};
constexpr Rect kObjectivesRect{212, 70, 145, 250};
constexpr Rect kCasualtyRect{300, 15, 130, 290};
constexpr Rect kArmoryRect{428, 150, 212, 198};

// The shared 0x3d* "next/done" click area, code-exact: id 0x367 rect
// (0x24e,0x1b7)-(0x271,0x1c9) -- the ONLY hotspot state_BuildPhaseControls'
// 0x3d5 case registers (menu.md). Routes to "return to game".
constexpr Rect kDoneRect{590, 439, 35, 18};

constexpr uint8_t kCaptionInk = 224;

}  // namespace

Rect CommandTentScreen::doneButtonRect() { return kDoneRect; }

Rect CommandTentScreen::hotspotRect(TentHotspot h) {
    switch (h) {
        case TentHotspot::kReturn: return kReturnRect;
        case TentHotspot::kObjectives: return kObjectivesRect;
        case TentHotspot::kCasualty: return kCasualtyRect;
        case TentHotspot::kArmory: return kArmoryRect;
        case TentHotspot::kNone: break;
    }
    return {};
}

const char* CommandTentScreen::hotspotCaption(TentHotspot h) {
    switch (h) {
        case TentHotspot::kReturn: return "return to game";
        case TentHotspot::kObjectives: return "objectives report";
        case TentHotspot::kCasualty: return "casualty report";
        case TentHotspot::kArmory: return "weapons report";
        case TentHotspot::kNone: break;
    }
    return nullptr;
}

TentHotspot CommandTentScreen::hitTest(int x, int y) {
    // The code-exact done button counts as "return" and wins if it overlaps.
    if (kDoneRect.contains(x, y)) return TentHotspot::kReturn;
    if (kReturnRect.contains(x, y)) return TentHotspot::kReturn;
    if (kObjectivesRect.contains(x, y)) return TentHotspot::kObjectives;
    if (kCasualtyRect.contains(x, y)) return TentHotspot::kCasualty;
    if (kArmoryRect.contains(x, y)) return TentHotspot::kArmory;
    return TentHotspot::kNone;
}

const char* CommandTentScreen::backdropArtName(int side) {
    return side == 1 ? "UCOMMAND.LBM" : "CCOMMAND.LBM";
}

const char* CommandTentScreen::armoryNotice() {
    return "The Armory is not yet implemented in this port.";
}

CommandTentScreen::CommandTentScreen(int playerSide) : side_(playerSide) {}

void CommandTentScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    hovered_ = TentHotspot::kNone;

    ctx.style.resolve(ctx.palette.master());
    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() / backdropArtName(side_));
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
    }

    if (ctx.cursor) ctx.cursor->setShape(0);  // hand cursor
}

void CommandTentScreen::route(AppContext& ctx, TentHotspot h) {
    switch (h) {
        case TentHotspot::kReturn:
            if (onReturn_) onReturn_(ctx);
            break;
        case TentHotspot::kObjectives:
            if (onObjectives_) onObjectives_(ctx);
            break;
        case TentHotspot::kCasualty:
            if (onCasualty_) onCasualty_(ctx);
            break;
        case TentHotspot::kArmory:
            // Andy's scope ruling: Armory DEFERRED -- a visible not-implemented
            // notice, not silent.
            if (ctx.screens) ctx.screens->showNotice(ctx, armoryNotice());
            break;
        case TentHotspot::kNone:
            break;
    }
}

void CommandTentScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::MouseMove) {
        hovered_ = hitTest(e.x, e.y);
        return;
    }
    if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape) {
        route(ctx, TentHotspot::kReturn);  // Escape = back to the game
        return;
    }
    if (e.type == UiEvent::MouseDown) route(ctx, hitTest(e.x, e.y));
}

void CommandTentScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, backdrop_, 0, 0);
    else
        fb.clear(0);

    // The hover caption for whatever hotspot the pointer is over
    // (gameplay.md §4: "hover text names each target").
    if (ctx.menuFont) {
        if (const char* cap = hotspotCaption(hovered_))
            parchment::drawCentered(fb, *ctx.menuFont, 320, 456, cap, kCaptionInk);
    }
}

}  // namespace cwg2
