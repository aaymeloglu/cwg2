#include "shell/screens/scenario_select_screen.h"

#include <algorithm>
#include <exception>
#include <string>

#include "assets/lbm.h"
#include "gamedata/game_set.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Screen geometry, in 640x480 content pixels ---------------------------
// STARTJ.LBM is a screen-position template: each sprite's atlas rect is also
// where it is drawn (the flags excepted — see below). Measured from the atlas
// (connected-component scan) and cross-checked against re/oracle/
// 04-battle-select.png by compositing the two LBMs.

constexpr int kScreenW = 640;

// The two gold list wells.
constexpr Rect kWellLeft{10, 101, 229, 152};    // HISTORICAL
constexpr Rect kWellRight{401, 101, 229, 152};  // ALTERNATE
constexpr int kFrameInset = 12;   // gold border thickness before the interior
constexpr int kGutter = 20;       // baked scrollbar track on the well's right
constexpr int kRowH = 13;         // list row height (small font h9 + padding)

// Flag pickers: a fixed on-screen slot per side; the ATLAS SOURCE selects the
// variant (faded when the side isn't chosen, full-colour when it is). The three
// packed atlas cells per side are faded / mid / full; the port uses faded+full.
constexpr Rect kFlagConf{28, 23, 82, 64};    // screen slot (Confederate)
constexpr Rect kFlagConfFull{201, 23, 82, 64};  // atlas source when selected
constexpr Rect kFlagUnion{473, 20, 84, 72};  // screen slot (US) == its atlas home
constexpr Rect kFlagUnionFaded{291, 20, 84, 72};  // atlas source when NOT selected

// Gold instruction panel (static welcome text).
constexpr Rect kInstrPanel{104, 267, 432, 79};

// Embossed bottom plates (atlas rect == screen rect; the label is drawn on top).
constexpr Rect kBtnOptionsRect{10, 371, 86, 27};
constexpr Rect kBtnBackRect{10, 403, 86, 27};
constexpr Rect kBtnStartRect{544, 403, 86, 27};

// Status strip along the very bottom. BACKDRP5's own bottom 20px are the green
// colour-key (index 0); the port paints its own dark strip over them so the
// status text has a clean bed and no green band leaks through.
constexpr Rect kStatusBar{0, 460, kScreenW, 20};

// Palette indices, shared byte-for-byte between BACKDRP5 and STARTJ across
// 10..236 (verified), so drawing through the backdrop master is exact.
constexpr uint8_t kInkDark = 34;    // near-black: headings, list rows, labels
constexpr uint8_t kInkLight = 224;  // cream: selected row + status text
constexpr uint8_t kSelFill = 96;    // dark brown bar behind the selected row
constexpr uint8_t kStatusFill = 128;  // dark red status strip
constexpr uint8_t kThumb = 96;      // scrollbar thumb

// The static instruction paragraph (shellflow.md row 5 wording). UI chrome text,
// not game data — safe to author here (the shell is English/ASCII only).
const char* kInstructions[] = {
    "Welcome, General.",
    "",
    "To get started:",
    "Select a battle from either the Historical or Alternate list.",
    "Choose which army you will command by clicking on a flag.",
    "Press the Options button to set game options prior to play.",
    "When your selections are complete, press Start to begin.",
};

Rect wellInterior(const Rect& well) {
    return Rect{well.x + kFrameInset, well.y + kFrameInset,
               well.w - kFrameInset - kGutter, well.h - 2 * kFrameInset};
}

// Cut `s` to the longest prefix whose drawn width fits `maxW`, so a long
// scenario name can't spill past the well frame into the gutter.
std::string fitWidth(const FontAtlas& font, const std::string& s, int maxW) {
    if (font.textWidth(s) <= maxW) return s;
    std::string out;
    int w = 0;
    for (char c : s) {
        int gw = font.glyphWidth(static_cast<unsigned char>(c));
        if (w + gw > maxW) break;
        out.push_back(c);
        w += gw;
    }
    return out;
}

void drawCentered(IndexedFramebuffer& fb, const FontAtlas& font, int cx, int y,
                  const std::string& s, uint8_t color) {
    font.drawText(fb, cx - font.textWidth(s) / 2, y, s, color);
}

}  // namespace

Rect ScenarioSelectScreen::wellRect(bool historical) {
    return historical ? kWellLeft : kWellRight;
}
Rect ScenarioSelectScreen::flagRectConfederate() { return kFlagConf; }
Rect ScenarioSelectScreen::flagRectUnion() { return kFlagUnion; }

Rect ScenarioSelectScreen::buttonRect(int id) {
    switch (id) {
        case kBtnOptions: return kBtnOptionsRect;
        case kBtnBack: return kBtnBackRect;
        case kBtnStart: return kBtnStartRect;
        default: return {};
    }
}

int ScenarioSelectScreen::visibleRows() {
    return wellInterior(kWellLeft).h / kRowH;
}

void ScenarioSelectScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    // The ScreenManager builds a fresh screen per transition, so these start
    // empty/default — but clear them anyway so enter() is a total reset and
    // can't accumulate if the instance is ever reused.
    historical_.clear();
    alternate_.clear();
    selectedRow_ = -1;
    selectedHistorical_ = true;
    topHist_ = topAlt_ = 0;
    side_ = ArmySide::None;

    // Resolve style against the live master BEFORE the art try (screens
    // invariant, mirrored from main_menu): the failure path's showNotice() needs
    // a drawable style. The success path re-resolves against BACKDRP5's palette.
    ctx.style.resolve(ctx.palette.master());
    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() / "BACKDRP5.LBM");
        atlas_ = loadLbm(ctx.paths.picsDir() / "STARTJ.LBM");
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);  // STARTJ shares 10..236
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        ctx.screens->showNotice(ctx, e.what());
    }

    // Populate the two lists from the scenario corpus, split on the historical
    // flag. listScenarios() already sorts by fullName (the UI order); a corrupt
    // scenario becomes a `problems` entry rather than aborting the listing.
    try {
        Listing<ScenarioListEntry> listing = listScenarios(ctx.paths);
        for (const ScenarioListEntry& e : listing.entries) {
            (e.info.historical != 0 ? historical_ : alternate_)
                .push_back(e.info.fullName);
        }
        if (!listing.problems.empty()) {
            std::string msg = "Some scenarios could not be read:\n";
            const int kMaxShown = 8;
            int shown = 0;
            for (const std::string& p : listing.problems) {
                if (shown++ == kMaxShown) {
                    msg += "…and " +
                           std::to_string(static_cast<int>(listing.problems.size()) -
                                          kMaxShown) +
                           " more.";
                    break;
                }
                msg += p + "\n";
            }
            ctx.screens->showNotice(ctx, msg);
        }
    } catch (const std::exception& e) {
        // A missing SCENARIO directory (no corpus) throws; surface it, leave the
        // lists empty. Only raise if the art path didn't already put up a notice.
        if (!ctx.screens->noticeOpen()) ctx.screens->showNotice(ctx, e.what());
    }

    updateStatus();
    // Hand cursor everywhere on the select screens, buttons included (row 9).
    if (ctx.cursor) ctx.cursor->setShape(0);
}

void ScenarioSelectScreen::updateStatus() {
    if (selectedRow_ < 0) {
        status_ = "Select A Historical Battle";
    } else if (side_ == ArmySide::None) {
        status_ = "Choose Which Army You Will Command";
    } else {
        status_ = "Press Start To Begin";
    }
}

void ScenarioSelectScreen::select(bool historical, int row) {
    const std::vector<std::string>& list = historical ? historical_ : alternate_;
    if (row < 0 || list.empty()) {
        selectedRow_ = -1;
    } else {
        selectedHistorical_ = historical;
        selectedRow_ = std::min(row, static_cast<int>(list.size()) - 1);
        // Scroll the chosen row into the visible window.
        int& top = historical ? topHist_ : topAlt_;
        if (selectedRow_ < top) top = selectedRow_;
        else if (selectedRow_ >= top + visibleRows())
            top = selectedRow_ - visibleRows() + 1;
    }
    updateStatus();
}

void ScenarioSelectScreen::onClick(AppContext& ctx, int x, int y) {
    // Buttons first (they sit over the parchment, no overlap with the wells).
    if (kBtnOptionsRect.contains(x, y)) {
        ctx.screens->requestPhase(GamePhase::Options);
        return;
    }
    if (kBtnBackRect.contains(x, y)) {
        ctx.screens->requestPhase(GamePhase::MainMenu);
        return;
    }
    if (kBtnStartRect.contains(x, y)) {
        if (selectedRow_ >= 0 && side_ != ArmySide::None) {
            ctx.screens->showNotice(
                ctx, "This is the Stage 4 shell — battle loading arrives in "
                     "Stage 5.");
        } else {
            // Not ready: no phase change. The status line already names the
            // missing step (pick a battle, or choose an army), so just refresh
            // it. A louder cue (flash/beep) would be a Task 22 fidelity call.
            updateStatus();
        }
        return;
    }

    // Army pickers.
    if (kFlagConf.contains(x, y)) {
        side_ = ArmySide::Confederate;
        updateStatus();
        return;
    }
    if (kFlagUnion.contains(x, y)) {
        side_ = ArmySide::Union;
        updateStatus();
        return;
    }

    // List wells: pick the row under the click, or page via the gutter.
    for (bool hist : {true, false}) {
        const Rect well = wellRect(hist);
        if (!well.contains(x, y)) continue;
        const Rect in = wellInterior(well);
        const std::vector<std::string>& list = hist ? historical_ : alternate_;
        int& top = hist ? topHist_ : topAlt_;
        if (x >= in.x + in.w) {
            // Gutter click: jump the view proportionally to the click position.
            if (static_cast<int>(list.size()) > visibleRows()) {
                double frac =
                    static_cast<double>(y - in.y) / std::max(1, in.h);
                int maxTop = static_cast<int>(list.size()) - visibleRows();
                top = std::clamp(static_cast<int>(frac * maxTop), 0, maxTop);
            }
            return;
        }
        // Row hit-test, but only within the interior proper: reject the left
        // gold frame (x < in.x) and the bottom dead zone below the last VISIBLE
        // row. Without the visibleRows() guard, a click in that dead zone would
        // map to top+visibleRows()+ — an off-screen/scrolled row — and select
        // something the user can't see.
        if (x >= in.x && y >= in.y) {
            int vis = (y - in.y) / kRowH;
            int row = top + vis;
            if (vis < visibleRows() && row < static_cast<int>(list.size()))
                select(hist, row);
        }
        return;
    }
}

void ScenarioSelectScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        // With nothing selected, the first movement key lands on the top row
        // (standard list behaviour) rather than stepping off an implied cursor.
        // Once there is a selection, the LOW bound must be clamped to 0 HERE,
        // not left to select(): select() reads a negative row as "clear the
        // selection" (its empty-list case), so an unclamped Up at row 0 or
        // PageUp near the top would wipe the selection instead of holding. The
        // high bound is safe — select() clamps it to the last row.
        const bool none = selectedRow_ < 0;
        const int last =
            static_cast<int>((selectedHistorical_ ? historical_ : alternate_)
                                 .size()) -
            1;
        switch (e.keycode) {
            case UiKey::Escape:
                ctx.screens->requestPhase(GamePhase::MainMenu);  // = BACK
                return;
            case UiKey::Up:
                select(selectedHistorical_,
                       none ? 0 : std::max(0, selectedRow_ - 1));
                return;
            case UiKey::Down:
                select(selectedHistorical_, none ? 0 : selectedRow_ + 1);
                return;
            case UiKey::PageUp:
                select(selectedHistorical_,
                       none ? 0 : std::max(0, selectedRow_ - visibleRows()));
                return;
            case UiKey::PageDown:
                select(selectedHistorical_,
                       none ? 0 : selectedRow_ + visibleRows());
                return;
            case UiKey::Home:
                select(selectedHistorical_, 0);
                return;
            case UiKey::End:
                select(selectedHistorical_, last);
                return;
            default:
                return;
        }
    }
    // Buttons/rows/flags act on press (MouseDown), not release. This diverges
    // from the toolkit Button (which fires on MouseUp) and from the original,
    // whose OPTIONS/BACK/START plates visibly depress before acting. Deliberate
    // for Stage 4: list-row selection wants press semantics anyway, and the
    // screen draws no pressed-plate state yet. TODO(fidelity, Task 22): give the
    // three plates a pressed frame and fire them on release.
    if (e.type == UiEvent::MouseDown) onClick(ctx, e.x, e.y);
}

void ScenarioSelectScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_) {
        blitImage(fb, backdrop_, 0, 0);
        // Composite the STARTJ subset this phase shows (index 0 = transparent).
        blitImageRect(fb, atlas_, kWellLeft.x, kWellLeft.y, kWellLeft.w,
                      kWellLeft.h, kWellLeft.x, kWellLeft.y, true);
        blitImageRect(fb, atlas_, kWellRight.x, kWellRight.y, kWellRight.w,
                      kWellRight.h, kWellRight.x, kWellRight.y, true);
        blitImageRect(fb, atlas_, kInstrPanel.x, kInstrPanel.y, kInstrPanel.w,
                      kInstrPanel.h, kInstrPanel.x, kInstrPanel.y, true);
        // Flags: faded until that side is chosen, full-colour once it is.
        // TODO(fidelity, Task 22): the polarity is unverified. The at-rest
        // oracle (04-battle-select.png) shows BOTH flags fairly saturated, and
        // the selected state was never captured (the oracle crashed on the flag
        // click). The original may instead render both saturated at rest and
        // FADE the unchosen side after a pick. Re-check when the oracle data
        // issue is fixed and flip the faded/full mapping if so.
        const Rect conf =
            side_ == ArmySide::Confederate ? kFlagConfFull : kFlagConf;
        blitImageRect(fb, atlas_, conf.x, conf.y, conf.w, conf.h, kFlagConf.x,
                      kFlagConf.y, true);
        const Rect us = side_ == ArmySide::Union ? kFlagUnion : kFlagUnionFaded;
        blitImageRect(fb, atlas_, us.x, us.y, us.w, us.h, kFlagUnion.x,
                      kFlagUnion.y, true);
        // Bottom plates.
        for (const Rect& b : {kBtnOptionsRect, kBtnBackRect, kBtnStartRect})
            blitImageRect(fb, atlas_, b.x, b.y, b.w, b.h, b.x, b.y, true);
    } else {
        fb.clear(0);
    }

    // Status strip (also covers BACKDRP5's green key band at the bottom).
    fillRect(fb, kStatusBar.x, kStatusBar.y, kStatusBar.w, kStatusBar.h,
             kStatusFill);

    // All text is guarded on the fonts (present in the real app, absent in some
    // headless tests). Headings/labels/status use the menu font; list rows and
    // the instruction paragraph use the denser small font.
    if (ctx.menuFont) {
        const FontAtlas& f = *ctx.menuFont;
        drawCentered(fb, f, kScreenW / 2, 24, "WHICH ARMY", kInkDark);
        drawCentered(fb, f, kScreenW / 2, 40, "WILL YOU", kInkDark);
        drawCentered(fb, f, kScreenW / 2, 56, "COMMAND?", kInkDark);
        drawCentered(fb, f, kWellLeft.x + kWellLeft.w / 2, kWellLeft.y - 14,
                     "HISTORICAL BATTLES", kInkDark);
        drawCentered(fb, f, kWellRight.x + kWellRight.w / 2, kWellRight.y - 14,
                     "ALTERNATE BATTLES", kInkDark);
        drawCentered(fb, f, kBtnOptionsRect.x + kBtnOptionsRect.w / 2,
                     kBtnOptionsRect.y + 10, "OPTIONS", kInkDark);
        drawCentered(fb, f, kBtnBackRect.x + kBtnBackRect.w / 2,
                     kBtnBackRect.y + 10, "BACK", kInkDark);
        drawCentered(fb, f, kBtnStartRect.x + kBtnStartRect.w / 2,
                     kBtnStartRect.y + 10, "START", kInkDark);
        drawCentered(fb, f, kScreenW / 2, kStatusBar.y + 6, status_, kInkLight);
    }

    const FontAtlas* listFont = ctx.smallFont ? ctx.smallFont.get() : ctx.menuFont.get();
    if (listFont) {
        // Instruction paragraph.
        int iy = kInstrPanel.y + 8;
        for (const char* line : kInstructions) {
            listFont->drawText(fb, kInstrPanel.x + 12, iy, line, kInkDark);
            iy += listFont->height() + 2;
        }
        // The two lists.
        for (bool hist : {true, false}) {
            const Rect well = wellRect(hist);
            const Rect in = wellInterior(well);
            const std::vector<std::string>& list =
                hist ? historical_ : alternate_;
            const int top = hist ? topHist_ : topAlt_;
            const int rows = visibleRows();
            for (int k = 0; k < rows; ++k) {
                int idx = top + k;
                if (idx >= static_cast<int>(list.size())) break;
                int ry = in.y + k * kRowH;
                bool sel =
                    (selectedRow_ == idx && selectedHistorical_ == hist);
                uint8_t ink = kInkDark;
                if (sel) {
                    fillRect(fb, in.x - 2, ry - 1, in.w + 4, kRowH, kSelFill);
                    ink = kInkLight;
                }
                listFont->drawText(fb, in.x, ry + 2,
                                   fitWidth(*listFont, list[idx], in.w), ink);
            }
            // Scrollbar thumb in the baked gold gutter.
            int n = static_cast<int>(list.size());
            if (n > rows) {
                int trackY = well.y + kFrameInset;
                int trackH = well.h - 2 * kFrameInset;
                int thumbH = std::max(8, trackH * rows / n);
                int maxTop = n - rows;
                int thumbY =
                    trackY + (trackH - thumbH) * top / std::max(1, maxTop);
                fillRect(fb, well.x + well.w - kGutter + 4, thumbY, 8, thumbH,
                         kThumb);
            }
        }
    }
}

}  // namespace cwg2
