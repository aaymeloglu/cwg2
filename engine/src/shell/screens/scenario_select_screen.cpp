#include "shell/screens/scenario_select_screen.h"

#include <algorithm>
#include <exception>
#include <iterator>
#include <memory>
#include <string>

#include "assets/lbm.h"
#include "assets/pcx.h"
#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "gamedata/resolve_sibling.h"
#include "gamedata/turn_schedule.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Screen geometry, in 640x480 content pixels ---------------------------
// STARTJ.LBM is a screen-position template: each sprite's atlas rect is also
// where it is drawn (the flags excepted — see below). Measured from the atlas
// (connected-component scan) and cross-checked against re/oracle/
// 04-battle-select.png by compositing the two LBMs.

constexpr int kScreenW = 640;

// The two gold list wells. The frame inset, gutter, and row pitch live in
// parchment:: (shared with campaign select); only these per-screen rects differ.
constexpr Rect kWellLeft{10, 101, 229, 152};    // HISTORICAL
constexpr Rect kWellRight{401, 101, 229, 152};  // ALTERNATE

// Flag pickers: a fixed on-screen slot per side; the ATLAS SOURCE selects the
// variant (faded when the side isn't chosen, full-colour when it is). The three
// packed atlas cells per side are faded / mid / full; the port uses faded+full.
constexpr Rect kFlagConf{28, 23, 82, 64};    // screen slot (Confederate)
constexpr Rect kFlagConfFull{201, 23, 82, 64};  // atlas source when selected
constexpr Rect kFlagUnion{473, 20, 84, 72};  // screen slot (US) == its atlas home
constexpr Rect kFlagUnionFaded{291, 20, 84, 72};  // atlas source when NOT selected

// Gold instruction panel (static welcome text).
constexpr Rect kInstrPanel{104, 267, 432, 79};

// Margin (px) the .OVW preview keeps off the gold well frames on every side --
// see the render() citation on the contained preview (playtest bug 4).
constexpr int kPreviewInset = 4;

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
// The scrollbar thumb is a raised gold bevel resolved from the live palette
// (parchment::resolveThumbColors), not a fixed index.

// START-without-selection validation modal. Verbatim owner capture of the
// original's dialog, byte-for-byte the same as strings.txt id 0082074e
// (s_..._0082074e, the scendlg.c "must choose a Flag and a Scenario" string):
// the original disables the OK/Start plate until a scenario is picked
// (ui_ScenSelectDlg 0046f340 gates GetDlgItem(dlg,1) on DAT_005288cc>0) and
// pops this modal when Start is pressed without BOTH a flag and a scenario.
// The port keeps Start always-clickable and shows the modal on the miss.
constexpr const char* kStartValidationMsg =
    "Sir, you must choose a Flag and a Scenario before starting.\n"
    "Make sure the Options are to your liking,\n"
    "as some can only be set before the battle.";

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

void ScenarioSelectScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    // The ScreenManager builds a fresh screen per transition, so these start
    // empty/default — but clear them anyway so enter() is a total reset and
    // can't accumulate if the instance is ever reused.
    historical_.clear();
    alternate_.clear();
    histDesc_.clear();
    altDesc_.clear();
    histPath_.clear();
    altPath_.clear();
    scenarioDir_ = ctx.paths.scenarioDir();
    ovwPreviewLoaded_ = false;
    histList_ = ListBox(kWellLeft);
    altList_ = ListBox(kWellRight);
    selectedHistorical_ = true;
    side_ = ArmySide::None;
    // Stage 7 Task 15: latch which lane sent us here (screen.h's own
    // AppContext::vsAiEntry citation) -- read once at enter(), not re-read
    // on every click, so this visit's seat decision can't drift if the
    // field's live value ever changes before START is pressed.
    vsAi_ = ctx.vsAiEntry;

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
            const bool hist = e.info.historical != 0;
            (hist ? historical_ : alternate_).push_back(e.info.fullName);
            (hist ? histDesc_ : altDesc_).push_back(e.info.shortDescription);
            (hist ? histPath_ : altPath_).push_back(e.manifestPath);
        }
        if (!listing.problems.empty()) {
            std::string msg = "Some scenarios could not be read:\n";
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
        // A missing SCENARIO directory (no corpus) throws; surface it, leave the
        // lists empty. Only raise if the art path didn't already put up a notice.
        if (!ctx.screens->noticeOpen()) ctx.screens->showNotice(ctx, e.what());
    }

    // Build the two skinned wells over a shared parchment skin (both wells have
    // the same geometry/colours). Rows use the readable menu font (FIX: list-
    // font), the dark selection bar with cream ink, and a raised gold thumb (FIX:
    // scrollbar). onSelect enforces the cross-list single selection: selecting in
    // one well clears the other and records which side the selection lives in.
    const parchment::ThumbColors tc =
        parchment::resolveThumbColors(ctx.palette.master());
    listSkin_.emplace(ctx.menuFont.get(), kInkDark, kInkLight, kSelFill,
                      tc.face, tc.lite, tc.dark);
    histList_.setSkin(&*listSkin_);
    altList_.setSkin(&*listSkin_);
    histList_.onSelect = [this](int) {
        altList_.clearSelection();
        selectedHistorical_ = true;
        updateStatus();
        updateOvwPreview();
    };
    altList_.onSelect = [this](int) {
        histList_.clearSelection();
        selectedHistorical_ = false;
        updateStatus();
        updateOvwPreview();
    };
    histList_.setItems(historical_);
    altList_.setItems(alternate_);

    updateStatus();
    // Hand cursor everywhere on the select screens, buttons included (row 9).
    if (ctx.cursor) ctx.cursor->setShape(0);
}

void ScenarioSelectScreen::updateOvwPreview() {
    ovwPreviewLoaded_ = false;
    const int sel = activeList().selected();
    const std::vector<std::filesystem::path>& paths = selectedHistorical_ ? histPath_ : altPath_;
    if (sel < 0 || sel >= static_cast<int>(paths.size())) return;

    try {
        std::filesystem::path ovwName = paths[static_cast<size_t>(sel)].stem();
        ovwName += ".OVW";
        ovwPreview_ = loadPcx(resolveSiblingCaseInsensitive(scenarioDir_, ovwName.string()));
        ovwPreviewLoaded_ = true;
    } catch (const std::exception&) {
        ovwPreviewLoaded_ = false;
    }
}

void ScenarioSelectScreen::updateStatus() {
    if (activeList().selected() < 0) {
        status_ = "Select A Historical Battle";
    } else if (side_ == ArmySide::None) {
        status_ = "Choose Which Army You Will Command";
    } else {
        status_ = "Press Start To Begin";
    }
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
        if (activeList().selected() >= 0 && side_ != ArmySide::None) {
            const int sel = activeList().selected();
            const std::filesystem::path& manifestPath =
                (selectedHistorical_ ? histPath_ : altPath_)[static_cast<size_t>(sel)];
            try {
                ScenarioSet set = loadScenarioSet(ctx.paths, manifestPath);
                // scf.md "first_player side assignment": 0 = Confederate,
                // 1 = Union — the same mapping ArmySide's two non-None values
                // follow (select_common.h).
                const int playerSide = side_ == ArmySide::Confederate ? 0 : 1;
                const bool night = turnScheduleIsNight(ctx.paths, set.info.firstTurn.hour);
                auto model = std::make_unique<BattleModel>(std::move(set));
                model->playerSide = playerSide;
                model->night = night;
                // Stage 7 Task 15: the vs-AI lane seats the computer on the
                // UNCHOSEN side -- the flag pick already doubles as the human's
                // side choice in BOTH lanes (below); vsAi_ is the only extra
                // bit the AI seat needs (ai.md "Seat encoding": the original's
                // 0x9cac/0x9cad menu commands write g_GameType from exactly
                // this same "which side did the human pick" choice). Hotseat
                // (vsAi_ false) leaves aiControlled at BattleState's own
                // {false,false} default -- both sides human, unchanged.
                if (vsAi_) {
                    model->state.aiControlled[static_cast<size_t>(1 - playerSide)] = true;
                }
                ctx.pendingBattle = std::move(model);
                // Task 10.5: START opens the pre-battle briefing, not the
                // battlefield directly (battlefield.md "Flow" -- discovered
                // after Task 10 wired this straight to Battle). BriefingScreen
                // hands pendingBattle on to GamePhase::Battle itself once its
                // own start is clicked/Entered.
                ctx.screens->requestPhase(GamePhase::Briefing);
            } catch (const std::exception& e) {
                ctx.screens->showNotice(ctx, e.what());
            }
        } else {
            // Not ready: no phase change. The original pops a modal naming the
            // requirement (both a Flag and a Scenario) rather than silently
            // ignoring the click; reuse the shared NoticeBox for it. The status
            // line still names the specific missing step underneath.
            ctx.screens->showNotice(ctx, kStartValidationMsg);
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

    // List wells: hand the click to the well it lands in. The skinned ListBox
    // rejects the gold frame + the dead zone, selects the row (its onSelect
    // clears the other well and refreshes the status), and does a proportional
    // jump for a gutter click.
    if (histList_.bounds.contains(x, y)) histList_.handleEvent(UiEvent::mouseDown(x, y));
    else if (altList_.bounds.contains(x, y)) altList_.handleEvent(UiEvent::mouseDown(x, y));
}

void ScenarioSelectScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        if (e.keycode == UiKey::Escape) {
            ctx.screens->requestPhase(GamePhase::MainMenu);  // = BACK
            return;
        }
        // The vertical/Home/End keys drive the active well. The ListBox owns the
        // "from no selection the first move lands on row 0" and both-ends clamp
        // semantics this screen used to hand-roll; its onSelect keeps the cross-
        // list selection and status in sync.
        activeList().handleEvent(e);
        return;
    }
    if (e.type == UiEvent::MouseWheel) {
        if (histList_.bounds.contains(e.x, e.y)) histList_.handleEvent(e);
        else if (altList_.bounds.contains(e.x, e.y)) altList_.handleEvent(e);
        return;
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
        // Polarity confirmed (battlefield.md S1, Task 10.5): clicking a flag
        // fills it with full colour; the unselected side stays faded. No
        // name-fill or other side effect exists ("name-fill-on-select" was a
        // Stage 4 guess, dropped).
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

    // S2: the selected battle's .OVW thumbnail, contained in the gap between
    // the two wells (the sepia bridge etching below is BACKDRP5's own constant
    // backdrop, unrelated -- this only shows while something is selected).
    //
    // FIX (playtest bug 4): the .OVW files run from 75x60 (Allatoona) up to
    // 270x258 -- far wider than the ~154px gap -- so blitting at native size let
    // large maps (Hardee/Atlanta is 270x222) overflow into the menus while small
    // ones floated tiny. The bug report is the overflow, and the oracle grounds
    // exactly that "contained, never clip the wells" safety property:
    // re/oracle/10-battle-select-populated.png keeps the preview inside the gap
    // with a small (~4px) margin -- kPreviewInset.
    //
    // HOW we contain it -- scale large overviews DOWN to fit, aspect preserved,
    // never upscale, centered -- is the OWNER's aesthetic preference, NOT decomp-
    // or oracle-pinned. The loader lane has no PCX-in-dialog site (loader.md's
    // .OVW row), and oracle 10 actually shows the original STRETCH-FILLS the box:
    // its overview (BULL2H, 240x165, aspect 1.46) is drawn at ~154x144 (aspect
    // ~1.0) -- an axis-independent stretch that distorts the map. So the oracle
    // backs only "contained", not the aspect rule. We keep aspect-preserve + no-
    // upscale because it matches the owner's stated preference (small maps stay
    // small, no distortion).
    // TODO(fidelity): strict fidelity would stretch-to-fill the box (distorting
    // aspect) like the original -- deferred; the owner prefers the current look.
    if (ovwPreviewLoaded_) {
        const Rect gap{kWellLeft.x + kWellLeft.w, kWellLeft.y,
                      kWellRight.x - (kWellLeft.x + kWellLeft.w), kWellLeft.h};
        const Rect box{gap.x + kPreviewInset, gap.y + kPreviewInset,
                       gap.w - 2 * kPreviewInset, gap.h - 2 * kPreviewInset};
        const Rect dst = fitRectDownscale(ovwPreview_.width, ovwPreview_.height, box);
        blitImageScaled(fb, ovwPreview_, dst.x, dst.y, dst.w, dst.h);
    }

    // Status strip (also covers BACKDRP5's green key band at the bottom).
    fillRect(fb, kStatusBar.x, kStatusBar.y, kStatusBar.w, kStatusBar.h,
             kStatusFill);

    // All text is guarded on the fonts (present in the real app, absent in some
    // headless tests). Headings, labels, status, and the instruction paragraph
    // use the menu/body font (the game's dominant UI font — cleaner than the list
    // font on these text panels, Task 22); only the list rows use the denser
    // small font.
    if (ctx.menuFont) {
        const FontAtlas& f = *ctx.menuFont;
        parchment::drawCentered(fb, f, kScreenW / 2, 24, "WHICH ARMY", kInkDark);
        parchment::drawCentered(fb, f, kScreenW / 2, 40, "WILL YOU", kInkDark);
        parchment::drawCentered(fb, f, kScreenW / 2, 56, "COMMAND?", kInkDark);
        parchment::drawCentered(fb, f, kWellLeft.x + kWellLeft.w / 2,
                                kWellLeft.y - 14, "HISTORICAL BATTLES", kInkDark);
        parchment::drawCentered(fb, f, kWellRight.x + kWellRight.w / 2,
                                kWellRight.y - 14, "ALTERNATE BATTLES", kInkDark);
        parchment::drawCentered(fb, f, kBtnOptionsRect.x + kBtnOptionsRect.w / 2,
                                kBtnOptionsRect.y + 10, "OPTIONS", kInkDark);
        parchment::drawCentered(fb, f, kBtnBackRect.x + kBtnBackRect.w / 2,
                                kBtnBackRect.y + 10, "BACK", kInkDark);
        parchment::drawCentered(fb, f, kBtnStartRect.x + kBtnStartRect.w / 2,
                                kBtnStartRect.y + 10, "START", kInkDark);
        parchment::drawCentered(fb, f, kScreenW / 2, kStatusBar.y + 6, status_,
                                kInkLight);
        // Gold panel: the selected battle's description once one is chosen (FIX:
        // description-update — the original pairs an EdtDescription with the
        // LstFullName list; ui.md ui_ScenSelectDlg), else the static welcome text.
        const int sel = activeList().selected();
        const std::vector<std::string>& descs =
            selectedHistorical_ ? histDesc_ : altDesc_;
        if (sel >= 0 && sel < static_cast<int>(descs.size()) && !descs[sel].empty()) {
            parchment::drawParagraph(fb, f, kInstrPanel, descs[sel], kInkDark);
        } else {
            const int lines = static_cast<int>(std::size(kInstructions));
            const parchment::InstructionLayout lay =
                parchment::instructionLayout(kInstrPanel.h, f.height(), lines);
            int iy = kInstrPanel.y + lay.topInset;
            for (const char* line : kInstructions) {
                f.drawText(fb, kInstrPanel.x + 12, iy, line, kInkDark);
                iy += lay.pitch;
            }
        }
    }

    // The two skinned wells draw their own rows (menu font), selection bar, and
    // raised gold thumbs over the baked gutters. Guarded on the menu font (the
    // skin's row font); the style arg is unused in skinned mode.
    if (ctx.menuFont) {
        histList_.render(fb, ctx.style, *ctx.menuFont);
        altList_.render(fb, ctx.style, *ctx.menuFont);
    }
}

}  // namespace cwg2
