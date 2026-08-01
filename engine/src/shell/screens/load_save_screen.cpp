#include "shell/screens/load_save_screen.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>

#include "assets/lbm.h"
#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "render/blit.h"
#include "render/palette.h"  // nearestIndex
#include "shell/screen_manager.h"
#include "shell/screens/battle_screen_restore.h"  // BattleScreenRestore -- doLoad()'s hand-off (Stage 9 T5)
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

void LoadSaveShellScreen::enter(AppContext& ctx) {
    // A fresh screen per transition (ScreenManager rebuilds), but reset anyway so
    // enter() is a total reset and can't accumulate if the instance is reused.
    // NOTE: the battle-menu overlay usage constructs a FRESH instance per open
    // too (BattleScreen's openSaveAs/openLoadShell), so this reset is belt-
    // and-suspenders there, not load-bearing -- but it's what makes a
    // main-menu re-entry (Back out, come back in) safe, which IS load-bearing.
    artLoaded_ = false;
    saves_.clear();
    list_ = ListBox(kWell);
    nameField_ = EditBox{kNameField};
    nameField_.setMaxLength(kMaxNameLen);
    nameField_.focused = true;  // the field owns the caret; it is always focused
    deleteConfirm_.reset();
    pendingDeleteName_.clear();
    lastSavedName_.clear();

    // Stage 9 T4: pick up which mode this entry is (screen.h's own citation
    // on why this is read fresh here rather than passed to a constructor --
    // the Factory is keyed on GamePhase alone for the main-menu route, and
    // the overlay route calls enter() directly but still goes through the
    // SAME ctx fields for one shared code path instead of two). Save mode's
    // name-field pre-fill: the battle's current save name, "" for a
    // never-yet-named battle (falls through to whatever the player types).
    mode_ = ctx.pendingLoadSaveMode;
    if (mode_ == LoadSaveShellMode::kSave) nameField_.setText(ctx.pendingSaveName);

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

    // Build the wood-skinned list well. The frame is drawn procedurally (render),
    // so the ListBox draws no chrome; rows use the readable menu font (FIX: list-
    // font), the wood selection bar with cream ink, and a flat gold-dark thumb.
    // onSelect fills the name field with the chosen save (the Win32 load-dialog
    // convention; the oracle shows only a caret, so a live-selection fill was
    // never captured — adopted here and noted for the fidelity check).
    listSkin_.emplace(ctx.menuFont.get(), cInk_, cCream_, cSel_, cGoldDark_);
    list_.setSkin(&*listSkin_);
    list_.onSelect = [this](int row) { nameField_.setText(saves_[row]); };
    list_.setItems(saves_);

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
    // Scan ctx.userSaveDir for *.SAV files; the list shows their stems (the
    // DOS-8.3 save name). Stage 9 T4: switched from ctx.paths.saveDir() (the
    // gitignored CORPUS SAVEGAME dir, TUTOR1/2's home) to the user's own save
    // location -- spec Decision 8: a real save is never written into, and a
    // real player's list must never show, the game-files tree. The WHOLE scan
    // is wrapped, not just the constructor: a missing dir AND a mid-scan
    // filesystem error (directory_iterator's operator++ is the throwing
    // overload) must degrade to an empty list, never escape enter() during a
    // phase transition — the never-crash invariant (mirrors the whole-loop
    // try/catch in game_set.cpp's lister). An empty/absent save dir is not an
    // error here — you simply have no saved games — so no notice, unlike a
    // missing scenario corpus, which is a real misconfiguration.
    //
    // Stage 9 T4 fix: `saves_.clear()` unconditionally, not just on the
    // exception path -- this used to be called ONLY ONCE per instance (from
    // enter(), which clears saves_ itself right before calling this), so the
    // missing clear here was invisible. Task 4 added a SECOND caller
    // (doSave()/doDelete(), refreshing the list mid-session without a fresh
    // enter()) that exposed it: a re-scan without this clear APPENDS to the
    // stale vector, so a just-deleted name that predates the last scan
    // survives as a duplicate-turned-stale entry after std::unique (which
    // only collapses ADJACENT duplicates, not a stale one sorted next to an
    // unrelated name).
    saves_.clear();
    try {
        for (const auto& entry :
             std::filesystem::directory_iterator(ctx.userSaveDir)) {
            if (isSaveFile(entry)) saves_.push_back(entry.path().stem().string());
        }
    } catch (const std::exception&) {
        saves_.clear();  // degrade a partial or failed scan to an empty list
    }
    std::sort(saves_.begin(), saves_.end());
    saves_.erase(std::unique(saves_.begin(), saves_.end()), saves_.end());
}

void LoadSaveShellScreen::dismiss(AppContext& ctx) {
    if (onDismiss_) onDismiss_(ctx);
    else if (ctx.screens) ctx.screens->requestPhase(ctx.screens->previousPhase());
}

void LoadSaveShellScreen::primaryAction(AppContext& ctx) {
    if (mode_ == LoadSaveShellMode::kSave) {
        if (saveEnabled()) doSave(ctx);
    } else {
        if (loadEnabled()) doLoad(ctx, saves_[size_t(list_.selected())]);
    }
}

void LoadSaveShellScreen::doLoad(AppContext& ctx, const std::string& name) {
    const std::filesystem::path path = ctx.userSaveDir / (name + ".sav");
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (ctx.screens) ctx.screens->showNotice(ctx, "Could not read that save file.");
        return;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (looksLikeOriginalSav(text)) {
        // spec Decision 2: the ORIGINAL game's own .SAV format is detected by
        // content (its `savegame=` key, no version marker) and refused with a
        // clear notice rather than misparsed -- original-save import is a
        // filed GitHub issue, not this task's scope.
        if (ctx.screens)
            ctx.screens->showNotice(ctx, "That is an original-format save — import is not yet supported.");
        return;
    }
    std::string err;
    const std::optional<SaveGame> sg = parseSaveText(text, &err);
    if (!sg) {
        if (ctx.screens) ctx.screens->showNotice(ctx, "Could not read that save (" + err + ").");
        return;
    }

    // Stage 9 Task 5: the real hand-off. Every fallible step below runs
    // BEFORE any ctx field is touched, so a failure anywhere here (an
    // unresolvable scenario stem, or a scenario that resolves but fails to
    // load) leaves ctx.pendingBattle/pendingRestore and the current phase
    // completely untouched -- notice + stay, never a half-applied load,
    // matching the "never half-enters" posture BattleScreen::enter() itself
    // already follows for a fresh battle's own risky loads.
    const std::filesystem::path manifest = findScenarioManifestByStem(ctx.paths, sg->scenarioStem);
    if (manifest.empty()) {
        if (ctx.screens)
            ctx.screens->showNotice(ctx, "No scenario named \"" + sg->scenarioStem + "\" was found.");
        return;
    }
    std::unique_ptr<BattleModel> model;
    try {
        ScenarioSet set = loadScenarioSet(ctx.paths, manifest);
        // T3's own TRAP (BattleModel's restore ctor defaults `hexOrders` to
        // `{}`): `sg->hexOrders` is threaded through explicitly here --
        // dropping it compiles fine and silently flattens every
        // movement-formed stack to ascending-index order (save_file_test.
        // cpp's own "movement-formed stack survives the FULL load path"
        // tooth exists to catch exactly that mistake at this exact call
        // shape).
        model = std::make_unique<BattleModel>(std::move(set), sg->state, sg->hexOrders);
    } catch (const std::exception& e) {
        if (ctx.screens) ctx.screens->showNotice(ctx, e.what());
        return;
    }
    model->playerSide = sg->playerSide;
    model->night = sg->night;
    model->selectedUnit = sg->selectedUnit;
    model->aiControlled = sg->aiControlled;

    // Undo (spec Decision 7): NOT restored. A loaded battle starts with an
    // EMPTY UndoStack by construction -- there is no undo field on
    // SaveGame/BattleScreenRestore to carry one, and BattleScreen::enter()
    // unconditionally clears undo_ on every entry into GamePhase::Battle,
    // restore included. Nothing further to do at this seam; noted here so
    // a future save-format addition doesn't "fix" what was never a gap.
    ctx.pendingBattle = std::move(model);
    ctx.pendingRestore = BattleScreenRestore{sg->rngState, sg->aiRngState, sg->aiPlans, sg->displayName};

    if (ctx.screens) ctx.screens->requestPhase(GamePhase::Battle);
    // Legal even when THIS screen is running as a BattleScreen overlay (the
    // battle-menu Load route, openLoadShell's own citation): requestPhase
    // (Battle) is a genuine phase transition that tears down the live
    // BattleScreen underneath -- and this overlay riding on top of it --
    // regardless of which route reached doLoad(), so the SAME call above
    // serves the main-menu Load (phase) route too, with no route-specific
    // branch needed here at all.
}

void LoadSaveShellScreen::doSave(AppContext& ctx) {
    // The main-menu route never calls setPendingSaveGame() (there is no live
    // battle to snapshot) -- Save mode is only ever entered from the battle
    // menu, which always supplies one first. A missing bundle here would mean
    // a caller reached Save mode some OTHER way; refuse rather than write a
    // save with no scenario/state at all.
    if (!pendingSave_) {
        if (ctx.screens) ctx.screens->showNotice(ctx, "Nothing to save.");
        return;
    }
    SaveGame sg = *pendingSave_;
    sg.displayName = nameField_.text();
    if (!writeSaveFile(ctx.userSaveDir / (sg.displayName + ".sav"), sg)) {
        if (ctx.screens) ctx.screens->showNotice(ctx, "Could not save the game.");
        return;
    }
    lastSavedName_ = sg.displayName;
    listSaves(ctx);       // refresh so the new/overwritten name shows in the well
    list_.setItems(saves_);
    dismiss(ctx);          // battle-menu route: closes the overlay, back to play
}

void LoadSaveShellScreen::openDeleteConfirm(AppContext& ctx) {
    if (!deleteEnabled()) return;
    pendingDeleteName_ = saves_[size_t(list_.selected())];
    deleteConfirm_ = std::make_unique<ConfirmModal>("Delete the saved game \"" + pendingDeleteName_ + "\"?");
    (void)ctx;  // no wood style to lend -- defaults to ctx.style (see the header's own citation)
}

void LoadSaveShellScreen::doDelete(AppContext& ctx, const std::string& name) {
    std::error_code ec;
    std::filesystem::remove(ctx.userSaveDir / (name + ".sav"), ec);
    if (nameField_.text() == name) nameField_.setText("");
    listSaves(ctx);
    list_.setItems(saves_);  // ListBox::setItems resets selection -- the deleted
                              // row can't stay "selected" pointing at nothing.
}

void LoadSaveShellScreen::onClick(AppContext& ctx, int x, int y) {
    // Buttons first (they sit over the wood, clear of the well).
    if (kDeleteButtonRect.contains(x, y)) {
        openDeleteConfirm(ctx);
        return;
    }
    if (kBackButtonRect.contains(x, y)) {
        dismiss(ctx);
        return;
    }
    if (kLoadButtonRect.contains(x, y)) {
        primaryAction(ctx);
        return;
    }

    // The list well: hand the click to the skinned ListBox. It rejects the gold
    // frame + dead zone, selects the row (its onSelect fills the name field), and
    // does a proportional jump for a gutter click.
    if (kWell.contains(x, y)) list_.handleEvent(UiEvent::mouseDown(x, y));
}

void LoadSaveShellScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // The delete confirm swallows every event while open (NoticeBox/
    // ConfirmModal's own established "modal owns input" contract, same
    // pattern BattleScreen::confirmModal_ uses).
    if (deleteConfirm_) {
        deleteConfirm_->handleEvent(ctx, e);
        if (deleteConfirm_->dismissed()) {
            const bool yes = deleteConfirm_->confirmed();
            const std::string target = pendingDeleteName_;
            deleteConfirm_.reset();
            pendingDeleteName_.clear();
            if (yes) doDelete(ctx, target);
        }
        return;
    }

    if (e.type == UiEvent::KeyDown) {
        switch (e.keycode) {
            case UiKey::Escape:  // = BACK
                dismiss(ctx);
                return;
            case UiKey::Enter:  // = LOAD or SAVE, per mode()
                // Discrete activation: ignore a held Enter's auto-repeat. (The
                // modal notice also swallows repeats once open, but guard here
                // too, matching the Button/Checkbox/notice idiom.)
                if (!e.isRepeat) primaryAction(ctx);
                return;
            // Vertical keys drive the list — the ListBox owns the land-on-0 and
            // both-ends clamp; its onSelect fills the name field. Home/End are
            // NOT forwarded: they stay ceded to the name field's caret (the wells
            // are short enough that Up/Down/PageUp/PageDown cover list nav).
            case UiKey::Up:
            case UiKey::Down:
            case UiKey::PageUp:
            case UiKey::PageDown:
                list_.handleEvent(e);
                return;
            default:
                // Backspace/Delete/Left/Right/Home/End go to the name field, so a
                // held Backspace repeats (Task 21 repeat-gate).
                nameField_.handleEvent(e);
                return;
        }
    }
    if (e.type == UiEvent::TextChar) {
        nameField_.handleEvent(e);
        return;
    }
    if (e.type == UiEvent::MouseWheel) {
        if (kWell.contains(e.x, e.y)) list_.handleEvent(e);  // scroll only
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
    const bool saveMode = mode_ == LoadSaveShellMode::kSave;
    const Plate plates[] = {
        {kDeleteButtonRect, "Delete", deleteEnabled()},
        {kBackButtonRect, "Back", true},
        {kLoadButtonRect, saveMode ? "Save" : "Load", saveMode ? saveEnabled() : loadEnabled()},
    };
    for (const Plate& p : plates) {
        fillRect(fb, p.r.x, p.r.y, p.r.w, p.r.h, p.enabled ? cGold_ : cWoodMid_);
        drawRaisedBevel(fb, p.r, p.enabled ? cGoldLite_ : cWoodLite_, cWoodDark_);
    }

    // All text is guarded on the fonts (present in the real app, absent in some
    // headless tests). Title/labels and the list rows use the menu font (the
    // rows via the skin, below). The name field prefers the menu font too (GH
    // #7 review round, following GH #24's fix): ctx.smallFont's carved 'c' is
    // pixel-identical to its 'o' in the shipped FONTS.LBM asset itself
    // (re/notes/fonts.md; OptionsScreen::chromeFont was the original fix
    // site), and this field renders arbitrary PLAYER-TYPED save names -- a
    // save named "Chancellorsville" would silently render its 'c' as a closed
    // ring indistinguishable from 'o'. Same swap, same shared helper
    // (screen.h's preferMenuFont) OptionsScreen already uses.
    const FontAtlas* nameFieldFont = preferMenuFont(ctx);

    if (ctx.menuFont) {
        const FontAtlas& f = *ctx.menuFont;
        f.drawText(fb, kPanel.x + 22, kPanel.y + 12, saveMode ? "Save a Game" : "Load a Game", cGoldLite_);
        for (const Plate& p : plates)
            parchment::drawCentered(fb, f, p.r.x + p.r.w / 2, p.r.y + 8, p.label,
                                    p.enabled ? cInk_ : cWoodDark_);
    }

    if (nameFieldFont) {
        // Name field text + caret (the field is always focused).
        const Rect nin{kNameField.x + 3, kNameField.y + 3, kNameField.w - 6,
                       kNameField.h - 6};
        const std::string shown =
            parchment::fitWidth(*nameFieldFont, nameField_.text(), nin.w);
        nameFieldFont->drawText(fb, nin.x, nin.y, shown, cInk_);
        int cx = nin.x + nameFieldFont->textWidth(shown.substr(
                             0, std::min<size_t>(nameField_.caret(), shown.size())));
        vLine(fb, cx, nin.y, nameFieldFont->height(), cInk_);
    }

    // The save list: the wood-skinned ListBox draws its rows (menu font), the
    // wood selection bar with cream ink, and the flat gold thumb over the gold
    // gutter. Guarded on the menu font (the skin's row font).
    if (ctx.menuFont) list_.render(fb, ctx.style, *ctx.menuFont);

    if (deleteConfirm_) deleteConfirm_->render(ctx, fb);
}

}  // namespace cwg2
