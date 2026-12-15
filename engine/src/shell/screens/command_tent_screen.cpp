#include "shell/screens/command_tent_screen.h"

#include <exception>

#include "assets/lbm.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// Hotspot rects measured from capture 43 in 640x480 content pixels.
// The painted tent is original phase 0x3d2; 0x3d5 is the separate cmdmap
// screen. These regions cover missing masks only. Where regions overlap,
// hitTest's return->objectives->casualty->armory priority resolves the seam.
//   return     = binocular officer on the chestnut horse (dominant fg-left group)
//   objectives = the bearded officer on the grey/white horse (center)
//   casualty   = the Confederate flag + the two mounted officers to its right
//   armory     = the cannon battery + crew at the right edge
constexpr Rect kReturnRect{20, 62, 230, 278};
constexpr Rect kObjectivesRect{212, 70, 145, 250};
constexpr Rect kCasualtyRect{300, 15, 130, 290};
constexpr Rect kArmoryRect{428, 150, 212, 198};

// Shared 0x3d* next/done area, id 0x367: (590,439)-(625,457).
// Retained as the port's return shortcut; the separate original 0x3d5
// registration does not establish the painted tent's hover regions.
constexpr Rect kDoneRect{590, 439, 35, 18};

}  // namespace

Rect CommandTentScreen::doneButtonRect() { return kDoneRect; }

Rect CommandTentScreen::hotspotRect(TentHotspot h) {
    switch (h) {
        case TentHotspot::kReturn: return kReturnRect;
        case TentHotspot::kObjectives: return kObjectivesRect;
        case TentHotspot::kCasualty: return kCasualtyRect;
        case TentHotspot::kArmory: return kArmoryRect;
        case TentHotspot::kReinforcements:  // irregular, paintedHit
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
        case TentHotspot::kReinforcements: return "Reinforcement Report";  // string 149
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

CommandTentScreen::CommandTentScreen(int side) : side_(side) {}

void CommandTentScreen::enter(AppContext& ctx) {
    widgets_ = {};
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

    try {
        mask_ = loadLbm(ctx.paths.picsDir() / (side_ == 1 ? "U5COLOR.LBM" : "C5COLOR.LBM"));
    } catch (const std::exception&) {
        mask_ = {};
    }
    if (const char* track = musicTrack(side_)) playMusic(ctx, track);
    updateCursor(ctx, false);
}

const char* CommandTentScreen::musicTrack(int side) {
    // state_ChangePhase (0043cce0) case 0x3d2: id 4 (Dixie_C, "Rebel Command Tent") when g_CurrentPlayer
    // is 0, else id 3 (Batcry_C, "Union Command Tent"). The backdrop is keyed on the same global, and the
    // port keys both on side_ (#182).
    return musicFileForId(side == 0 ? 4 : 3);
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
            if (onArmory_) onArmory_(ctx);
            break;
        case TentHotspot::kReinforcements:
            if (onReinforcements_) onReinforcements_(ctx);
            break;
        case TentHotspot::kNone:
            break;
    }
}

void CommandTentScreen::updateCursor(AppContext& ctx, bool active) const {
    if (!ctx.cursor) return;
    // 004caeb0 passes the current side's hover/idle pair to all five widgets.
    const int id = side_ == 1 ? (active ? 0x1e : 0x1d) : (active ? 0x16 : 0x15);
    ctx.cursor->setShape(SpriteCursor::frameForCursorId(id));
}

int CommandTentScreen::maskIndex(int x, int y) const {
    if (x < 0 || y < 0 || x >= mask_.width || y >= mask_.height) return 0;
    return mask_.pixels[size_t(y * mask_.width + x)];
}

TentHotspot CommandTentScreen::paintedHit(int x, int y) const {
    if (mask_.pixels.empty() || kDoneRect.contains(x, y)) return hitTest(x, y);
    // 004fe470..004fe4bf, 00448e40. Both sides use the same indices in different places.
    switch (maskIndex(x, y)) {
        case 1: return TentHotspot::kObjectives;
        case 2: return TentHotspot::kReturn;
        case 3: return TentHotspot::kReinforcements;
        case 4: return TentHotspot::kCasualty;
        case 5: return TentHotspot::kArmory;
        default: return TentHotspot::kNone;
    }
}

void CommandTentScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (!widgets_.captured() && e.type == UiEvent::MouseMove) {
        hovered_ = paintedHit(e.x, e.y);
        updateCursor(ctx, hovered_ != TentHotspot::kNone);
        return;
    }
    if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape) {
        route(ctx, TentHotspot::kReturn);  // Escape = back to the game
        return;
    }
    if (e.type != UiEvent::MouseDown && e.type != UiEvent::MouseUp) return;
    const auto hit = paintedHit(e.x, e.y);
    const int command = widgets_.handleMaskedEvent(e, hit == TentHotspot::kNone ? UiWidgetList::kNone
                                                                               : static_cast<int>(hit));
    if (command != UiWidgetList::kNone) route(ctx, static_cast<TentHotspot>(command));
}

void CommandTentScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, backdrop_, 0, 0);
    else
        fb.clear(0);

    // Original painted tent: phase 0x3d2 message window (197,439),
    // input_DrawMsgBarText (0042acc0) offset (20,6), menu font, preserve ink.
    if (ctx.menuFont) {
        if (const char* cap = hotspotCaption(hovered_))
            ctx.menuFont->drawTextPreserve(fb, 217, 445, cap);
    }
}

}  // namespace cwg2
