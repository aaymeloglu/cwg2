#include "shell/screens/load_save_screen.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>

#include "assets/lbm.h"
#include "render/blit.h"
#include "render/palette.h"  // nearestIndex
#include "shell/screen_manager.h"
#include "shell/screens/select_common.h"  // parchment:: well helpers
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Panel geometry, in 640x480 content pixels ----------------------------
// The wood panel matches the decomp file-list blit rect (100,120)-(537,359)
// (ui.md: render_WinGBitBlt composites g_WinGCompositeDib there). Interior rects
// measured against re/oracle/07-load.png as fractions of the panel and rounded.
constexpr Rect kPanel{100, 120, 437, 239};

// Name field (top): a wide sunken gold well. DOS-8.3 save stems are <= 8 chars,
// so the field caps there.
constexpr Rect kNameField{114, 154, 231, 20};
constexpr int kMaxNameLen = 8;

// Gold list well below the name field. Same gold-well helpers (frame inset 12,
// gutter 20, row pitch 13) the parchment select screens use — the load well is
// the same kind of well, just at a different rect.
constexpr Rect kWell{112, 178, 231, 126};

// The three embossed plates along the bottom of the panel.
constexpr Rect kDeleteButtonRect{114, 316, 64, 24};
constexpr Rect kBackButtonRect{198, 316, 64, 24};
constexpr Rect kLoadButtonRect{282, 316, 64, 24};

// Load/Delete arrive in Stage 8; the shell only navigates.
constexpr const char* kStage8Notice =
    "This is the Stage 4 shell — saving and loading arrive in Stage 8.";

// A raised bevel (light top+left, dark bottom+right) 2px thick, over an already
// filled rect. drawSunkenBevel is the same with the colours swapped.
void drawRaisedBevel(IndexedFramebuffer& fb, const Rect& r, uint8_t lite,
                     uint8_t dark) {
    hLine(fb, r.x, r.y, r.w, lite);
    hLine(fb, r.x, r.y + 1, r.w - 1, lite);
    vLine(fb, r.x, r.y, r.h, lite);
    vLine(fb, r.x + 1, r.y, r.h - 1, lite);
    hLine(fb, r.x, r.y + r.h - 1, r.w, dark);
    hLine(fb, r.x + 1, r.y + r.h - 2, r.w - 1, dark);
    vLine(fb, r.x + r.w - 1, r.y, r.h, dark);
    vLine(fb, r.x + r.w - 2, r.y + 1, r.h - 1, dark);
}
void drawSunkenBevel(IndexedFramebuffer& fb, const Rect& r, uint8_t lite,
                     uint8_t dark) {
    drawRaisedBevel(fb, r, dark, lite);
}

// Whether a directory entry is a save file: a regular file with a ".sav"
// extension, matched case-insensitively (the shipped saves are uppercase .SAV).
bool isSaveFile(const std::filesystem::directory_entry& e) {
    std::error_code ec;
    if (!e.is_regular_file(ec)) return false;
    std::string ext = e.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".sav";
}

}  // namespace

Rect LoadSaveShellScreen::panelRect() { return kPanel; }
Rect LoadSaveShellScreen::nameFieldRect() { return kNameField; }
Rect LoadSaveShellScreen::wellRect() { return kWell; }

Rect LoadSaveShellScreen::buttonRect(int id) {
    switch (id) {
        case kDeleteButton: return kDeleteButtonRect;
        case kBackButton: return kBackButtonRect;
        case kLoadButton: return kLoadButtonRect;
        default: return {};
    }
}

int LoadSaveShellScreen::visibleRows() { return parchment::visibleRows(kWell); }

void LoadSaveShellScreen::enter(AppContext& ctx) {
    // A fresh screen per transition (ScreenManager rebuilds), but reset anyway so
    // enter() is a total reset and can't accumulate if the instance is reused.
    artLoaded_ = false;
    saves_.clear();
    selectedRow_ = -1;
    top_ = 0;
    nameField_ = EditBox{kNameField};
    nameField_.setMaxLength(kMaxNameLen);
    nameField_.focused = true;  // the field owns the caret; it is always focused

    // Resolve style against the live master BEFORE the art try (screens
    // invariant): the failure path's showNotice() needs a drawable style. The
    // panel is drawn procedurally, so this palette is also what the chrome
    // colours resolve against.
    ctx.style.resolve(ctx.palette.master());
    try {
        backdrop_ = loadLbm(ctx.paths.picsDir() / "TITLE.LBM");
        artLoaded_ = true;
        ctx.palette.setMaster(backdrop_.palette);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        ctx.screens->showNotice(ctx, e.what());
    }

    resolveColors(ctx);  // after the palette is installed
    listSaves(ctx);      // an empty/absent save dir is valid: no saves, no notice

    if (ctx.cursor) ctx.cursor->setShape(0);  // HAND, per shellflow row 9
}

void LoadSaveShellScreen::resolveColors(AppContext& ctx) {
    const auto& m = ctx.palette.master();
    cWoodDark_ = nearestIndex(m, Color{78, 40, 18});
    cWoodMid_ = nearestIndex(m, Color{120, 64, 28});
    cWoodLite_ = nearestIndex(m, Color{165, 96, 48});
    cGold_ = nearestIndex(m, Color{196, 158, 86});
    cGoldLite_ = nearestIndex(m, Color{228, 206, 150});
    cGoldDark_ = nearestIndex(m, Color{120, 92, 40});
    cInk_ = nearestIndex(m, Color{30, 18, 8});
    cCream_ = nearestIndex(m, Color{236, 224, 186});
    cSel_ = nearestIndex(m, Color{92, 60, 24});
}

void LoadSaveShellScreen::listSaves(AppContext& ctx) {
    // Scan saveDir() for *.SAV files; the list shows their stems (the DOS-8.3
    // save name). The WHOLE scan is wrapped, not just the constructor: a missing
    // dir AND a mid-scan filesystem error (directory_iterator's operator++ is the
    // throwing overload) must degrade to an empty list, never escape enter()
    // during a phase transition — the never-crash invariant (mirrors the
    // whole-loop try/catch in game_set.cpp's lister). An empty/absent save dir is
    // not an error here — you simply have no saved games — so no notice, unlike a
    // missing scenario corpus, which is a real misconfiguration. Load/delete is
    // Stage 8.
    try {
        for (const auto& entry :
             std::filesystem::directory_iterator(ctx.paths.saveDir())) {
            if (isSaveFile(entry)) saves_.push_back(entry.path().stem().string());
        }
    } catch (const std::exception&) {
        saves_.clear();  // degrade a partial or failed scan to an empty list
    }
    std::sort(saves_.begin(), saves_.end());
    saves_.erase(std::unique(saves_.begin(), saves_.end()), saves_.end());
}

void LoadSaveShellScreen::select(int row) {
    if (row < 0 || saves_.empty()) {
        selectedRow_ = -1;
        return;
    }
    selectedRow_ = std::min(row, static_cast<int>(saves_.size()) - 1);
    top_ = parchment::scrollToShow(kWell, top_, selectedRow_);
    // Selecting a row fills the name field with that save's name — the Win32
    // load-dialog convention (the oracle capture shows an empty field with only
    // a caret, so a live-selection fill was never captured; adopted here as the
    // standard behaviour and noted for the Task 22 fidelity check).
    nameField_.setText(saves_[selectedRow_]);
}

void LoadSaveShellScreen::boundaryNotice(AppContext& ctx) {
    ctx.screens->showNotice(ctx, kStage8Notice);
}

void LoadSaveShellScreen::onClick(AppContext& ctx, int x, int y) {
    // Buttons first (they sit over the wood, clear of the well).
    if (kDeleteButtonRect.contains(x, y)) {
        if (deleteEnabled()) boundaryNotice(ctx);  // no real deletion — Stage 8
        return;
    }
    if (kBackButtonRect.contains(x, y)) {
        ctx.screens->requestPhase(ctx.screens->previousPhase());
        return;
    }
    if (kLoadButtonRect.contains(x, y)) {
        if (loadEnabled()) boundaryNotice(ctx);
        return;
    }

    // The list well: pick the row under the click, or page via the gutter.
    if (kWell.contains(x, y)) {
        if (parchment::inGutter(kWell, x)) {
            if (static_cast<int>(saves_.size()) > visibleRows())
                top_ = parchment::gutterTop(kWell, static_cast<int>(saves_.size()), y);
            return;
        }
        int row = parchment::rowAt(kWell, top_, x, y);
        if (row >= 0 && row < static_cast<int>(saves_.size())) select(row);
        return;
    }
}

void LoadSaveShellScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        const bool none = selectedRow_ < 0;
        switch (e.keycode) {
            case UiKey::Escape:  // = BACK
                ctx.screens->requestPhase(ctx.screens->previousPhase());
                return;
            case UiKey::Enter:  // = LOAD (Stage 8 boundary)
                // Discrete activation: ignore a held Enter's auto-repeat. (The
                // modal notice also swallows repeats once open, but guard here
                // too, matching the Button/Checkbox/notice idiom.)
                if (!e.isRepeat && loadEnabled()) boundaryNotice(ctx);
                return;
            // Vertical keys drive the list. With nothing selected the first move
            // lands on the top row (standard list behaviour); the low bound is
            // clamped to 0 here so an Up at row 0 holds rather than clearing (a
            // negative row is select()'s "clear" case).
            case UiKey::Up:
                if (!saves_.empty()) select(none ? 0 : std::max(0, selectedRow_ - 1));
                return;
            case UiKey::Down:
                if (!saves_.empty()) select(none ? 0 : selectedRow_ + 1);
                return;
            case UiKey::PageUp:
                if (!saves_.empty())
                    select(none ? 0 : std::max(0, selectedRow_ - visibleRows()));
                return;
            case UiKey::PageDown:
                if (!saves_.empty()) select(none ? 0 : selectedRow_ + visibleRows());
                return;
            default:
                // Backspace/Delete/Left/Right/Home/End go to the name field, so a
                // held Backspace repeats (Task 21 repeat-gate). List Home/End are
                // deliberately ceded to the field's caret; the wells are short
                // enough that Up/Down/PageUp/PageDown cover list nav.
                nameField_.handleEvent(e);
                return;
        }
    }
    if (e.type == UiEvent::TextChar) {
        nameField_.handleEvent(e);
        return;
    }
    // Press-fire (MouseDown), matching the select screens: list selection wants
    // press semantics and the plates draw no pressed state yet. TODO(fidelity,
    // Task 22): depress the plates and fire on release.
    if (e.type == UiEvent::MouseDown) onClick(ctx, e.x, e.y);
}

void LoadSaveShellScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, backdrop_, 0, 0);  // TITLE.LBM: the menu art we overlay
    else
        fb.clear(0);

    // --- Wood panel ---
    fillRect(fb, kPanel.x, kPanel.y, kPanel.w, kPanel.h, cWoodMid_);
    drawRaisedBevel(fb, kPanel, cWoodLite_, cWoodDark_);

    // --- Name field: a sunken gold well ---
    fillRect(fb, kNameField.x, kNameField.y, kNameField.w, kNameField.h, cGold_);
    drawSunkenBevel(fb, kNameField, cGoldLite_, cWoodDark_);

    // --- List well: a sunken gold frame around a gold interior ---
    fillRect(fb, kWell.x, kWell.y, kWell.w, kWell.h, cGold_);
    drawSunkenBevel(fb, kWell, cGoldLite_, cWoodDark_);

    // --- Buttons: raised gold plates; dimmed to wood when disabled ---
    struct Plate { Rect r; const char* label; bool enabled; };
    const Plate plates[] = {
        {kDeleteButtonRect, "Delete", deleteEnabled()},
        {kBackButtonRect, "Back", true},
        {kLoadButtonRect, "Load", loadEnabled()},
    };
    for (const Plate& p : plates) {
        fillRect(fb, p.r.x, p.r.y, p.r.w, p.r.h, p.enabled ? cGold_ : cWoodMid_);
        drawRaisedBevel(fb, p.r, p.enabled ? cGoldLite_ : cWoodLite_, cWoodDark_);
    }

    // All text is guarded on the fonts (present in the real app, absent in some
    // headless tests). Title/labels use the menu font; list rows + name field
    // use the denser small font.
    const FontAtlas* listFont = ctx.smallFont ? ctx.smallFont.get() : ctx.menuFont.get();

    if (ctx.menuFont) {
        const FontAtlas& f = *ctx.menuFont;
        f.drawText(fb, kPanel.x + 22, kPanel.y + 12, "Load a Game", cGoldLite_);
        for (const Plate& p : plates)
            parchment::drawCentered(fb, f, p.r.x + p.r.w / 2, p.r.y + 8, p.label,
                                    p.enabled ? cInk_ : cWoodDark_);
    }

    if (listFont) {
        // Name field text + caret (the field is always focused).
        const Rect nin{kNameField.x + 3, kNameField.y + 3, kNameField.w - 6,
                       kNameField.h - 6};
        const std::string shown =
            parchment::fitWidth(*listFont, nameField_.text(), nin.w);
        listFont->drawText(fb, nin.x, nin.y, shown, cInk_);
        int cx = nin.x + listFont->textWidth(shown.substr(
                             0, std::min<size_t>(nameField_.caret(), shown.size())));
        vLine(fb, cx, nin.y, listFont->height(), cInk_);

        // List rows.
        const Rect in = parchment::wellInterior(kWell);
        const int rows = parchment::visibleRows(kWell);
        for (int k = 0; k < rows; ++k) {
            int idx = top_ + k;
            if (idx >= static_cast<int>(saves_.size())) break;
            int ry = in.y + k * parchment::kRowH;
            uint8_t ink = cInk_;
            if (idx == selectedRow_) {
                fillRect(fb, in.x - 2, ry - 1, in.w + 4, parchment::kRowH, cSel_);
                ink = cCream_;
            }
            listFont->drawText(fb, in.x, ry + 2,
                               parchment::fitWidth(*listFont, saves_[idx], in.w),
                               ink);
        }
        // Scrollbar thumb in the gold gutter.
        if (auto t = parchment::thumb(kWell, static_cast<int>(saves_.size()), top_))
            fillRect(fb, t->x, t->y, t->w, t->h, cGoldDark_);
    }
}

}  // namespace cwg2
