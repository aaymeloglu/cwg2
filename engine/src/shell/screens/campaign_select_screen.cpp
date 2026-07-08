#include "shell/screens/campaign_select_screen.h"

#include <algorithm>
#include <array>
#include <exception>
#include <iterator>
#include <string>

#include "assets/lbm.h"
#include "gamedata/game_set.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Screen geometry, in 640x480 content pixels ---------------------------
// Shared with battle select: same BACKDRP5 + STARTJ art, so the well, flags,
// instruction panel, bottom plates, and status strip sit at the same places.
// (Their rects are duplicated per screen deliberately — the shared unit only
// owns the well-interior math, not these positions.)

constexpr int kScreenW = 640;

// The single "CAMPAIGNS" list well (battle select's left well, same geometry).
constexpr Rect kWell{10, 101, 229, 152};

// The campaign-overview painting. The .MRT is a 640x480 image whose framed art
// occupies its top-left corner (index-0 elsewhere); blitting it colour-keyed at
// this origin lands the baked gold frame in the painting area, top-aligned with
// the well. Derived by matching DEFAULT.MRT to re/oracle/05-campaign-select.png
// (the .MRT's own gold-frame corner sits at ~(320,103) on screen; its frame is
// at (66,3) inside the .MRT, giving this 1:1 blit origin). Pixel-exact placement
// is a Task 22 fidelity check; the engine blits 1:1 (no scaling).
constexpr int kPaintingOriginX = 254;
constexpr int kPaintingOriginY = 100;
// The on-screen gold-frame rect (outer), for tests/reference only — the painting
// is drawn from the .MRT, which carries this frame; nothing is drawn from here.
constexpr Rect kPaintingFrame{320, 103, 261, 151};

// Flag pickers: fixed on-screen slot per side; the ATLAS SOURCE selects the
// variant (faded when the side isn't chosen, full-colour when it is).
constexpr Rect kFlagConf{28, 23, 82, 64};
constexpr Rect kFlagConfFull{201, 23, 82, 64};
constexpr Rect kFlagUnion{473, 20, 84, 72};
constexpr Rect kFlagUnionFaded{291, 20, 84, 72};

// Gold instruction panel (static welcome text).
constexpr Rect kInstrPanel{104, 267, 432, 79};

// Embossed bottom plates (atlas rect == screen rect; the label draws on top).
constexpr Rect kBtnOptionsRect{10, 371, 86, 27};
constexpr Rect kBtnBackRect{10, 403, 86, 27};
constexpr Rect kBtnStartRect{544, 403, 86, 27};

// Status strip along the very bottom (also covers BACKDRP5's green key band).
constexpr Rect kStatusBar{0, 460, kScreenW, 20};

// Palette indices, shared byte-for-byte between BACKDRP5 and STARTJ (verified),
// so drawing chrome/text through the parchment master is exact.
constexpr uint8_t kInkDark = 34;      // near-black: headings, list rows, labels
constexpr uint8_t kInkLight = 224;    // cream: selected row + status text
constexpr uint8_t kSelFill = 96;      // dark brown bar behind the selected row
constexpr uint8_t kStatusFill = 128;  // dark red status strip
// The scrollbar thumb is a raised gold bevel resolved from the live palette
// (parchment::resolveThumbColors), not a fixed index.

// The static instruction paragraph (shellflow.md row 6 / capture 05 wording).
// UI chrome text, not game data — safe to author here (English/ASCII shell).
const char* kInstructions[] = {
    "Welcome, General.",
    "",
    "To get started:",
    "Select a campaign from the Campaign list.",
    "Choose which army you will command by clicking on a flag.",
    "Press the Options button to set game options prior to play.",
    "When your selections are complete, press Start to begin.",
};

}  // namespace

Rect CampaignSelectScreen::wellRect() { return kWell; }
Rect CampaignSelectScreen::flagRectConfederate() { return kFlagConf; }
Rect CampaignSelectScreen::flagRectUnion() { return kFlagUnion; }
Rect CampaignSelectScreen::paintingFrame() { return kPaintingFrame; }

Rect CampaignSelectScreen::buttonRect(int id) {
    switch (id) {
        case kBtnOptions: return kBtnOptionsRect;
        case kBtnBack: return kBtnBackRect;
        case kBtnStart: return kBtnStartRect;
        default: return {};
    }
}

int CampaignSelectScreen::visibleRows() { return parchment::visibleRows(kWell); }

void CampaignSelectScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    campaigns_.clear();
    mrtPaths_.clear();
    defaultMrt_.clear();
    painting_ = IndexedImage{};
    selectedRow_ = -1;
    top_ = 0;
    side_ = ArmySide::None;
    std::fill(std::begin(chromeIndex_), std::end(chromeIndex_), false);

    // Resolve style against the live master BEFORE the art try (screens
    // invariant): the failure path's showNotice() needs a drawable style.
    ctx.style.resolve(ctx.palette.master());
    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() / "BACKDRP5.LBM");
        atlas_ = loadLbm(ctx.paths.picsDir() / "STARTJ.LBM");
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);  // STARTJ shares 10..236
        ctx.style.resolve(ctx.palette.master());
        // Indices the chrome/text/overlays own — protected from the painting's
        // palette band so those keep BACKDRP5's colours regardless of which
        // .MRT is shown (see showPainting).
        for (uint8_t px : backdrop_.pixels) chromeIndex_[px] = true;
        for (uint8_t px : atlas_.pixels) chromeIndex_[px] = true;
        for (uint8_t i : {kInkDark, kInkLight, kSelFill, kStatusFill})
            chromeIndex_[i] = true;
    } catch (const std::exception& e) {
        ctx.screens->showNotice(ctx, e.what());
    }

    // Populate the single list from the campaign corpus. listCampaigns() sorts
    // by fullName (the UI order); a corrupt campaign becomes a `problems` entry
    // rather than aborting the listing.
    try {
        Listing<CampaignListEntry> listing = listCampaigns(ctx.paths);
        for (const CampaignListEntry& e : listing.entries) {
            campaigns_.push_back(e.info.fullName);
            // The overview .MRT is the campaign's "portrait" sibling (same dir).
            mrtPaths_.push_back(e.cmpPath.parent_path() / e.info.portrait);
        }
        if (!listing.problems.empty()) {
            std::string msg = "Some campaigns could not be read:\n";
            const int kMaxShown = 8;
            int shown = 0;
            for (const std::string& p : listing.problems) {
                if (shown++ == kMaxShown) {
                    msg += "...and " +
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
        // A missing CAMPAIGN directory throws; surface it, leave the list empty.
        // Only raise if the art path didn't already put up a notice.
        if (!ctx.screens->noticeOpen()) ctx.screens->showNotice(ctx, e.what());
    }

    // At rest (no selection) the screen shows DEFAULT.MRT, the no-selection
    // overview art (capture 05). Its absence is non-fatal — the frame just stays
    // empty until a campaign is picked — so this is guarded separately from the
    // hard BACKDRP5/STARTJ load above.
    if (artLoaded_) {
        defaultMrt_ = ctx.paths.campaignDir() / "DEFAULT.MRT";
        showPainting(ctx, defaultMrt_);
    }

    updateStatus();
    // Hand cursor everywhere on the select screens, buttons included (row 9).
    if (ctx.cursor) ctx.cursor->setShape(0);
}

void CampaignSelectScreen::showPainting(AppContext& ctx,
                                        const std::filesystem::path& mrtPath) {
    IndexedImage next;
    try {
        next = loadLbm(mrtPath);
    } catch (const std::exception& e) {
        // Keep the previous painting; the overview art is not load-bearing.
        ctx.screens->showNotice(ctx, e.what());
        return;
    }
    painting_ = std::move(next);
    if (!artLoaded_) return;
    // Rebase to the parchment palette, then overlay the painting's colour band:
    // every index the chrome/text/overlays don't own takes the .MRT's colour, so
    // the vivid painting shows true while the parchment, gold, text, and the
    // port's own fills (selection bar, status strip) keep BACKDRP5's colours. A
    // few painting pixels authored on the protected fill indices (96/128, <1% of
    // the art) take the parchment colour there — a documented Task 22 nit.
    std::array<Color, 256> pal = backdrop_.palette;
    for (int i = 0; i < 256; ++i)
        if (!chromeIndex_[i]) pal[i] = painting_.palette[i];
    ctx.palette.setMaster(pal);
    ctx.style.resolve(ctx.palette.master());
}

void CampaignSelectScreen::updateStatus() {
    if (selectedRow_ < 0) {
        status_ = "Select A Campaign";
    } else if (side_ == ArmySide::None) {
        status_ = "Choose Which Army You Will Command";
    } else {
        status_ = "Press Start To Begin";
    }
}

void CampaignSelectScreen::select(AppContext& ctx, int row) {
    const int n = static_cast<int>(campaigns_.size());
    const int newRow = (row < 0 || n == 0) ? -1 : std::min(row, n - 1);
    if (newRow == selectedRow_) return;  // no change (e.g. Up at row 0)
    selectedRow_ = newRow;
    if (newRow >= 0) {
        top_ = parchment::scrollToShow(kWell, top_, newRow);
        showPainting(ctx, mrtPaths_[newRow]);
    } else if (!defaultMrt_.empty()) {
        showPainting(ctx, defaultMrt_);  // back to the no-selection default
    }
    updateStatus();
}

void CampaignSelectScreen::onClick(AppContext& ctx, int x, int y) {
    // Buttons first (they sit over the parchment, no overlap with the well).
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
                ctx, "This is the Stage 4 shell — campaign play arrives in "
                     "Stage 8.");
        } else {
            // Not ready: no phase change. The status line already names the
            // missing step (pick a campaign, or choose an army), so refresh it.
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

    // The list well: pick the row under the click, or page via the gutter.
    if (!kWell.contains(x, y)) return;
    if (parchment::inGutter(kWell, x)) {
        if (static_cast<int>(campaigns_.size()) > visibleRows())
            top_ = parchment::gutterTop(kWell, static_cast<int>(campaigns_.size()), y);
        return;
    }
    // rowAt() rejects the left gold frame and the dead zone below the last
    // visible row; the list-length clamp is ours (only we know the list size).
    int row = parchment::rowAt(kWell, top_, x, y);
    if (row >= 0 && row < static_cast<int>(campaigns_.size())) select(ctx, row);
}

void CampaignSelectScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        // With nothing selected, the first movement key lands on the top row
        // rather than stepping off an implied cursor. The low bound is clamped
        // to 0 HERE, not left to select(): select() reads a negative row as
        // "clear the selection", so an unclamped Up at row 0 / PageUp near the
        // top would drop back to the default painting instead of holding. The
        // high bound is safe — select() clamps it to the last row.
        const bool none = selectedRow_ < 0;
        const int last = static_cast<int>(campaigns_.size()) - 1;
        switch (e.keycode) {
            case UiKey::Escape:
                ctx.screens->requestPhase(GamePhase::MainMenu);  // = BACK
                return;
            case UiKey::Up:
                select(ctx, none ? 0 : std::max(0, selectedRow_ - 1));
                return;
            case UiKey::Down:
                select(ctx, none ? 0 : selectedRow_ + 1);
                return;
            case UiKey::PageUp:
                select(ctx, none ? 0 : std::max(0, selectedRow_ - visibleRows()));
                return;
            case UiKey::PageDown:
                select(ctx, none ? 0 : selectedRow_ + visibleRows());
                return;
            case UiKey::Home:
                select(ctx, 0);
                return;
            case UiKey::End:
                select(ctx, last);
                return;
            default:
                return;
        }
    }
    // Buttons/rows/flags act on press (MouseDown), not release — the same
    // deliberate divergence from the toolkit Button (which fires on MouseUp) and
    // from the original's depress-then-act plates as battle select. List-row
    // selection wants press semantics, and the screen draws no pressed-plate
    // state yet. TODO(fidelity, Task 22): pressed frame + fire on release.
    if (e.type == UiEvent::MouseDown) onClick(ctx, e.x, e.y);
}

void CampaignSelectScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_) {
        blitImage(fb, backdrop_, 0, 0);
        // Composite the STARTJ subset this phase shows (index 0 = transparent):
        // the one well, the instruction panel, the flags, the bottom plates.
        blitImageRect(fb, atlas_, kWell.x, kWell.y, kWell.w, kWell.h, kWell.x,
                      kWell.y, true);
        blitImageRect(fb, atlas_, kInstrPanel.x, kInstrPanel.y, kInstrPanel.w,
                      kInstrPanel.h, kInstrPanel.x, kInstrPanel.y, true);
        // Flags: faded until that side is chosen, full-colour once it is.
        // TODO(fidelity, Task 22): the polarity is unverified (same as battle
        // select — the at-rest oracle shows both flags saturated and the
        // selected state was never captured); flip the faded/full mapping if the
        // fixed oracle shows the original fades the unchosen side after a pick.
        const Rect conf =
            side_ == ArmySide::Confederate ? kFlagConfFull : kFlagConf;
        blitImageRect(fb, atlas_, conf.x, conf.y, conf.w, conf.h, kFlagConf.x,
                      kFlagConf.y, true);
        const Rect us = side_ == ArmySide::Union ? kFlagUnion : kFlagUnionFaded;
        blitImageRect(fb, atlas_, us.x, us.y, us.w, us.h, kFlagUnion.x,
                      kFlagUnion.y, true);
        for (const Rect& b : {kBtnOptionsRect, kBtnBackRect, kBtnStartRect})
            blitImageRect(fb, atlas_, b.x, b.y, b.w, b.h, b.x, b.y, true);
        // The campaign-overview painting. The .MRT supplies its own gold frame +
        // parchment margin; index 0 is the colour key so only the framed art
        // draws. A 1:1 blit at the fixed origin (no scaling) — the .MRT is
        // authored at screen scale.
        if (painting_.width > 0)
            blitImage(fb, painting_, kPaintingOriginX, kPaintingOriginY, true);
    } else {
        fb.clear(0);
    }

    // Status strip (also covers BACKDRP5's green key band at the bottom).
    fillRect(fb, kStatusBar.x, kStatusBar.y, kStatusBar.w, kStatusBar.h,
             kStatusFill);

    // Text is guarded on the fonts (present in the app, absent in some headless
    // tests). Headings, labels, status, and the instruction paragraph use the
    // menu/body font (the game's dominant UI font — cleaner than the list font
    // on these text panels, Task 22); only the list rows use the denser small
    // font.
    if (ctx.menuFont) {
        const FontAtlas& f = *ctx.menuFont;
        parchment::drawCentered(fb, f, kScreenW / 2, 24, "WHICH ARMY", kInkDark);
        parchment::drawCentered(fb, f, kScreenW / 2, 40, "WILL YOU", kInkDark);
        parchment::drawCentered(fb, f, kScreenW / 2, 56, "COMMAND?", kInkDark);
        parchment::drawCentered(fb, f, kWell.x + kWell.w / 2, kWell.y - 14,
                                "CAMPAIGNS", kInkDark);
        parchment::drawCentered(fb, f, kBtnOptionsRect.x + kBtnOptionsRect.w / 2,
                                kBtnOptionsRect.y + 10, "OPTIONS", kInkDark);
        parchment::drawCentered(fb, f, kBtnBackRect.x + kBtnBackRect.w / 2,
                                kBtnBackRect.y + 10, "BACK", kInkDark);
        parchment::drawCentered(fb, f, kBtnStartRect.x + kBtnStartRect.w / 2,
                                kBtnStartRect.y + 10, "START", kInkDark);
        parchment::drawCentered(fb, f, kScreenW / 2, kStatusBar.y + 6, status_,
                                kInkLight);
        // Instruction paragraph — laid out to fit within the 79px gold panel.
        const int lines = static_cast<int>(std::size(kInstructions));
        const parchment::InstructionLayout lay =
            parchment::instructionLayout(kInstrPanel.h, f.height(), lines);
        int iy = kInstrPanel.y + lay.topInset;
        for (const char* line : kInstructions) {
            f.drawText(fb, kInstrPanel.x + 12, iy, line, kInkDark);
            iy += lay.pitch;
        }
    }

    const FontAtlas* listFont =
        ctx.smallFont ? ctx.smallFont.get() : ctx.menuFont.get();
    if (listFont) {
        // The single list.
        const Rect in = parchment::wellInterior(kWell);
        const int rows = parchment::visibleRows(kWell);
        for (int k = 0; k < rows; ++k) {
            int idx = top_ + k;
            if (idx >= static_cast<int>(campaigns_.size())) break;
            int ry = in.y + k * parchment::kRowH;
            uint8_t ink = kInkDark;
            if (selectedRow_ == idx) {
                fillRect(fb, in.x - 2, ry - 1, in.w + 4, parchment::kRowH,
                         kSelFill);
                ink = kInkLight;
            }
            listFont->drawText(fb, in.x, ry + 2,
                               parchment::fitWidth(*listFont, campaigns_[idx], in.w),
                               ink);
        }
        // Scrollbar thumb: a raised gold bar in the baked gold gutter.
        if (auto t = parchment::thumb(kWell, static_cast<int>(campaigns_.size()), top_))
            parchment::drawThumb(fb, *t,
                                 parchment::resolveThumbColors(ctx.palette.master()));
    }
}

}  // namespace cwg2
