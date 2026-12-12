#include "shell/screens/options_screen.h"

#include <algorithm>

#include "assets/lbm.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "shell/screen_manager.h"
#include "shell/sfx_player.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// Caption strip height in pixels (the Win32 window frame the template's client
// units sit below). Not from the template — the DLGTEMPLATE describes only the
// client area; the caption is drawn by the frame.
constexpr int kCaptionH = 18;
// The port uses the game bitmap font for the Windows dialog. Allow the longer
// labels to fit without moving the template centre or the speed controls.
constexpr int kSidePadding = 18;

// Every interactive control's template rect, in dialog units (client-relative).
// Straight from re/export-resources/dialog_190.txt; the radio/checkbox groups
// are listed in the order the Prefs enums expect (so index == enum value).
struct DuRect { int x, y, w, h; };

// A radio option's template rect + its dialog-resource label text (GH #24:
// options_screen used to build every RadioGroup option with a "" label --
// the glyph/box drew fine but the text never did, unlike Checkbox which was
// always constructed with its real label string). Labels are the literal
// `text:` fields off re/export-resources/dialog_190.txt, one struct per
// control, same source CHECKBOX labels below already use.
struct RadioOption { DuRect r; const char* label; };

// Difficulty radios (ids 0x4e7..0x4e9): Beginner / Intermediate / Advanced.
constexpr RadioOption kDifficulty[] = {
    {{22, 44, 44, 10}, "Beginner"},
    {{22, 57, 55, 10}, "Intermediate"},
    {{22, 70, 49, 10}, "Advanced"}};
// Time-limit radios (ids 0x4e1..0x4e6): none/5/10/15/20/30, two columns.
constexpr RadioOption kTimeLimit[] = {
    {{21, 148, 33, 10}, "none"},    {{21, 161, 35, 10}, "5 Min."},
    {{21, 174, 39, 10}, "10 min."}, {{60, 148, 39, 10}, "15 min."},
    {{60, 161, 39, 10}, "20 min."}, {{60, 174, 39, 10}, "30 min."}};
// Music radios (ids 0x4ee..0x4f2): No Music / Historical / Alternate / Random.
constexpr RadioOption kMusic[] = {
    {{123, 42, 46, 10}, "No Music"},
    {{123, 55, 57, 10}, "Historical"},
    {{183, 42, 79, 10}, "Alternate Renditions"},
    {{183, 55, 77, 10}, "Random Selections"}};
// Combat-report radios: Always / Never / Only Attack / Only Defend.
constexpr RadioOption kCombat[] = {
    {{124, 98, 38, 10}, "Always"},
    {{124, 113, 35, 10}, "Never"},
    {{169, 98, 78, 10}, "Only When I Attack"},
    {{169, 113, 81, 10}, "Only When I Defend"}};

constexpr DuRect kFullVis{23, 96, 53, 10};
constexpr DuRect kLineOfSight{23, 110, 55, 10};
constexpr DuRect kLineOfFire{23, 123, 51, 10};
constexpr DuRect kSoundFx{119, 148, 61, 10};
constexpr DuRect kTurnSep{114, 161, 76, 10};
constexpr DuRect kAutoRes{119, 174, 99, 10};
constexpr DuRect kVideoClips{190, 148, 51, 10};
constexpr DuRect kAutoSelect{190, 161, 92, 10};
constexpr DuRect kScrollBar{19, 222, 81, 12};
constexpr DuRect kMoveBar{117, 222, 81, 12};
constexpr DuRect kConfirm{224, 221, 37, 15};

// Group-box frames + their caption text.
struct GroupBox { DuRect r; const char* label; };
constexpr GroupBox kGroups[] = {
    {{16, 33, 85, 50}, "Difficulty"},
    {{16, 86, 85, 50}, "Visibility Options"},
    {{16, 139, 85, 50}, "Time Limit"},
    {{117, 32, 162, 50}, "Music"},
    {{117, 87, 162, 50}, "Show After Combat Report?"},
};

// Free static labels (column headers + speed captions).
struct StaticText { DuRect r; const char* text; };
constexpr StaticText kStatics[] = {
    {{21, 12, 75, 8}, "These Options Must Be"},
    {{21, 22, 56, 8}, "Set Prior To Play:"},
    {{123, 12, 72, 8}, "These Options Can Be"},
    {{123, 22, 70, 8}, "Changed During Play:"},
    {{34, 208, 50, 8}, "Scrolling Speed"},
    {{129, 208, 57, 8}, "Movement Speed"},
    {{19, 239, 24, 8}, "Fastest"},
    {{74, 239, 26, 8}, "Slowest"},
    {{117, 239, 24, 8}, "Fastest"},
    {{172, 239, 26, 8}, "Slowest"},
};

// The two divider lines (a vertical rule between the columns, a horizontal rule
// above the speed bar). Drawn etched.
constexpr DuRect kVertDivider{109, 7, 1, 190};
constexpr DuRect kHorizDivider{-4, 197, 288, 1};

}  // namespace

Rect OptionsScreen::du(int x, int y, int w, int h) const {
    return Rect{originX_ + units_.toPixelsX(x), originY_ + units_.toPixelsY(y),
                units_.toPixelsX(w), units_.toPixelsY(h)};
}

void OptionsScreen::enter(AppContext& ctx) {
    confirmRequested_ = false;

    // Center the client area (template cx=280 cy=263) plus a caption strip.
    const int clientW = units_.toPixelsX(280);
    const int clientH = units_.toPixelsY(263);
    const int total = clientH + kCaptionH;
    originX_ = (IndexedFramebuffer::kWidth - clientW) / 2;
    originY_ = (IndexedFramebuffer::kHeight - total) / 2 + kCaptionH;

    // Keep the battle palette underneath the dialog.
    backdropLoaded_ = false;
    if (!battle_) {
        try {
            backdrop_ = loadLbm(ctx.paths.picsDir() / "BACKDRP5.LBM");
            backdropLoaded_ = true;
            ctx.palette.setMaster(backdrop_.palette);
        } catch (const std::exception&) {
            // A missing parchment does not block the dialog.
        }
    }
    ctx.style.resolve(ctx.palette.master());

    // The setup screen can discard its copy. In battle, audio changes take effect immediately.
    work_ = ctx.prefs ? *ctx.prefs : Prefs{};
    build(ctx);

    if (ctx.cursor) ctx.cursor->setShape(0);  // HAND, per shellflow row 9
}

void OptionsScreen::build(AppContext& ctx) {
    auto addRadio = [&](const RadioOption* opts, int n, int selected, bool enabled) {
        auto* g = widgets_.add(std::make_unique<RadioGroup>());
        for (int i = 0; i < n; ++i)
            g->addOption(du(opts[i].r.x, opts[i].r.y, opts[i].r.w, opts[i].r.h),
                         opts[i].label);
        g->setSelected(selected);
        g->enabled = enabled;
        return g;
    };
    auto addCheck = [&](const DuRect& r, const char* label, bool checked,
                        bool enabled) {
        auto* c = widgets_.add(std::make_unique<Checkbox>(
            du(r.x, r.y, r.w, r.h), label));
        c->setChecked(checked);
        c->enabled = enabled;
        return c;
    };

    difficulty_ = addRadio(kDifficulty, 3, static_cast<int>(work_.difficulty), !battle_);
    // Time Limit is greyed pre-battle (shellflow row 7).
    timeLimit_ = addRadio(kTimeLimit, 6, static_cast<int>(work_.timeLimit), false);
    music_ = addRadio(kMusic, 4, static_cast<int>(work_.music), true);
    combat_ = addRadio(kCombat, 4, static_cast<int>(work_.combatReport), true);

    // A resumed battle can have different visibility from the next scenario's defaults.
    const bool full = battle_ ? battle_->fullVisibility : work_.fullVisibility;
    const bool los = battle_ ? battle_->lineOfSight : work_.lineOfSight;
    fullVis_ = addCheck(kFullVis, "Full Visibility", full, !battle_);
    // 004d3700 and 004d3150 (controls 0x4d9/0x4da).
    lineOfSight_ = addCheck(kLineOfSight, "Line of Sight", !full && los, !full && !battle_);
    fullVis_->onChange = [this](bool full) {
        lineOfSight_->enabled = !full;
        if (full) lineOfSight_->setChecked(false);
    };
    lineOfFire_ = addCheck(kLineOfFire, "Line of Fire", work_.lineOfFire, !battle_);
    soundFx_ = addCheck(kSoundFx, "Sound Effects", work_.soundFx, true);
    if (battle_) {
        // 004d3150 writes the audio flags immediately while the dialog is up.
        music_->onChange = [this, &ctx](int choice) {
            if (ctx.prefs) ctx.prefs->music = static_cast<MusicMode>(choice);
            battle_->musicChanged(ctx);
        };
        soundFx_->onChange = [&ctx](bool enabled) {
            if (ctx.sfx) ctx.sfx->setEnabled(enabled);
        };
    }
    // Turn Separators carries WS_DISABLED in the template (style 0x58...).
    turnSeparators_ =
        addCheck(kTurnSep, "Turn Separators", work_.turnSeparators, false);
    autoResolution_ = addCheck(kAutoRes, "Auto-Resolution Switching",
                               work_.autoResolutionSwitching, true);
    videoClips_ = addCheck(kVideoClips, "Video Clips", work_.videoClips, true);
    autoSelect_ =
        addCheck(kAutoSelect, "Auto-Select Next Unit", work_.autoSelectNextUnit, true);

    scrollSpeed_ = widgets_.add(std::make_unique<ScrollBar>(
        du(kScrollBar.x, kScrollBar.y, kScrollBar.w, kScrollBar.h),
        /*vertical=*/false));
    scrollSpeed_->setRange(0, Prefs::kMaxSpeed, 10);
    scrollSpeed_->setValue(work_.scrollSpeed);
    moveSpeed_ = widgets_.add(std::make_unique<ScrollBar>(
        du(kMoveBar.x, kMoveBar.y, kMoveBar.w, kMoveBar.h), /*vertical=*/false));
    moveSpeed_->setRange(0, Prefs::kMaxSpeed, 10);
    moveSpeed_->setValue(work_.moveSpeed);

    // 004d35b8 compares with 100 before snapping to the 150 endpoint.
    for (auto* speed : {scrollSpeed_, moveSpeed_})
        speed->onChange = [speed](int value) {
            if (value >= 100) speed->setValue(Prefs::kMaxSpeed);
        };

    confirm_ = widgets_.add(std::make_unique<Button>(
        du(kConfirm.x, kConfirm.y, kConfirm.w, kConfirm.h), "Confirm",
        [this] { confirmRequested_ = true; }));
    widgets_.setFocus(confirm_);  // BS_DEFPUSHBUTTON: Enter/Space confirms
}

// The field list is spelled out five times — the Prefs struct, load(), save(),
// build() above, and commit() here. That duplication is intentional (full
// single-sourcing would be more machinery than 14 fields warrant); the guard is
// tests: prefs_test's round-trip covers load/save symmetry, and options_screen_
// test's "every field toggled" case covers this widget->Prefs direction, so a
// field forgotten in any one site fails a test rather than silently dropping.
void OptionsScreen::commit(AppContext& ctx) {
    work_.difficulty = static_cast<Difficulty>(std::max(0, difficulty_->selectedIndex()));
    work_.timeLimit = static_cast<TimeLimit>(std::max(0, timeLimit_->selectedIndex()));
    work_.music = static_cast<MusicMode>(std::max(0, music_->selectedIndex()));
    work_.combatReport = static_cast<CombatReport>(std::max(0, combat_->selectedIndex()));
    if (!battle_) {
        work_.fullVisibility = fullVis_->checked();
        work_.lineOfSight = lineOfSight_->checked();
        work_.lineOfFire = lineOfFire_->checked();
    }
    work_.soundFx = soundFx_->checked();
    work_.videoClips = videoClips_->checked();
    work_.turnSeparators = turnSeparators_->checked();
    work_.autoSelectNextUnit = autoSelect_->checked();
    work_.autoResolutionSwitching = autoResolution_->checked();
    // DEVIATION (#340): 004d354d..004d35bd writes four bytes at adjacent
    // addresses. Keep the two delays independent when applying the sliders.
    work_.scrollSpeed = scrollSpeed_->value();
    work_.moveSpeed = moveSpeed_->value();

    if (ctx.prefs) {
        *ctx.prefs = work_;
        ctx.prefs->save(ctx.prefsPath);  // best-effort; a save failure is silent
    }
    if (ctx.sfx && ctx.sfx->enabled() != work_.soundFx) ctx.sfx->setEnabled(work_.soundFx);
    if (battle_) {
        battle_->close();
        return;
    }
    // The music choice takes effect on the way back: the select screen's phaseMusic goes
    // through playMusic, which stops the music under No Music and otherwise restarts id 1
    // (Johny). ui_OptionsDlgProc (004d3150) does the same outside a battle as each radio
    // is clicked: 0x4ee only clears the flag, so the stream pump starves; 0x4ef/0x4f1/0x4f2
    // play id 1. The battle callback above picks id 0x13.
    if (ctx.screens) ctx.screens->requestPhase(ctx.screens->previousPhase());
}

void OptionsScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // During play the original edits live settings. Setup retains its existing cancel behavior.
    if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape) {
        if (battle_) commit(ctx);
        else if (ctx.screens) ctx.screens->requestPhase(ctx.screens->previousPhase());
        return;
    }
    // Enter = the default Confirm button, even if focus has moved elsewhere.
    // Commit is discrete (it writes prefs to disk); a held Enter must not
    // re-commit every repeat, so consume the auto-repeat without acting.
    if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Enter) {
        if (!e.isRepeat) commit(ctx);
        return;
    }
    widgets_.handleEvent(e);
    if (confirmRequested_) {
        confirmRequested_ = false;
        commit(ctx);
    }
}

// GH #24 / re/notes/fonts.md: kSmallFontSpec's carved 'c' (row 0x23) is
// pixel-identical to its 'o' -- verified against the shipped FONTS.LBM
// (ink-mask compare) AND against a real in-game screenshot
// (re/oracle/47-armory-weapons-report.png's "Purchase:" label renders the
// same closed 'c'), so this is a baked ORIGINAL-asset defect, not a port
// carve bug -- the original never exposed it because this dialog is a real
// Win32 GDI dialog there (MS Sans Serif), not this bitmap font. kMenuFontSpec
// (row 0)'s 'c' IS distinct from 'o' (font_atlas_test.cpp pins both), so this
// screen deliberately prefers menuFont over the shell's usual smallFont-first
// choice -- every other font metric (height, textWidth) is generic, so the
// rest of this screen's layout is unaffected by the swap. The preference
// itself now lives in screen.h's preferMenuFont (a second call site,
// LoadSaveShellScreen's save-name field, needed the identical swap for the
// GH #7 review round), so this is a thin forward, not a second copy.
const FontAtlas* OptionsScreen::chromeFont(AppContext& ctx) {
    return preferMenuFont(ctx);
}

void OptionsScreen::drawChrome(AppContext& ctx, IndexedFramebuffer& fb) const {
    const FontAtlas* f = chromeFont(ctx);

    // Group-box frames: gap the top border for the caption (only if we can
    // measure it; without a font, draw a solid frame).
    for (const GroupBox& g : kGroups) {
        Rect r = du(g.r.x, g.r.y, g.r.w, g.r.h);
        int gap = f ? f->textWidth(g.label) + 4 : 0;
        ctx.style.drawGroupBox(fb, r, gap);
    }

    // Etched divider lines (shadow over highlight, one pixel down-right).
    Rect v = du(kVertDivider.x, kVertDivider.y, kVertDivider.w, kVertDivider.h);
    vLine(fb, v.x, v.y, v.h, ctx.style.textColor(false));
    vLine(fb, v.x + 1, v.y, v.h, ctx.style.selectedTextColor());
    Rect hd = du(kHorizDivider.x, kHorizDivider.y, kHorizDivider.w, kHorizDivider.h);
    hLine(fb, hd.x, hd.y, hd.w, ctx.style.textColor(false));
    hLine(fb, hd.x, hd.y + 1, hd.w, ctx.style.selectedTextColor());

    if (!f) return;  // text below needs a font; chrome above does not

    const uint8_t ink = ctx.style.textColor(true);
    for (const GroupBox& g : kGroups) {
        Rect r = du(g.r.x, g.r.y, g.r.w, g.r.h);
        f->drawText(fb, r.x + Win95Style::kGroupLabelInset,
                    r.y - f->height() / 2, g.label, ink);
    }
    for (const StaticText& s : kStatics) {
        Rect r = du(s.r.x, s.r.y, s.r.w, s.r.h);
        f->drawText(fb, r.x, r.y, s.text, ink);
    }
}

void OptionsScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    // Backdrop: the caller's parchment if we have it, else a plain gray fill so
    // the dialog still reads as a centered Win95 modal.
    if (backdropLoaded_) {
        blitImage(fb, backdrop_, 0, 0);
    } else if (!battle_) {
        ctx.style.drawPanel(fb, {0, 0, IndexedFramebuffer::kWidth,
                                 IndexedFramebuffer::kHeight});
    }

    const int clientW = units_.toPixelsX(280);
    const int clientH = units_.toPixelsY(263);
    // Whole window (caption + client) as one raised panel, then a caption strip.
    ctx.style.drawPanel(
        fb, {originX_ - kSidePadding, originY_ - kCaptionH, clientW + 2 * kSidePadding, kCaptionH + clientH});
    ctx.style.drawSelectionBar(
        fb, {originX_ - kSidePadding + 3, originY_ - kCaptionH + 2, clientW + 2 * kSidePadding - 6, kCaptionH - 3});

    drawChrome(ctx, fb);

    const FontAtlas* f = chromeFont(ctx);
    if (f) {
        f->drawText(fb, originX_ + 6, originY_ - kCaptionH + 4, "Options",
                    ctx.style.selectedTextColor());
        widgets_.render(fb, ctx.style, *f);
    }
}

int OptionsScreen::controlCount() const {
    return (difficulty_ != nullptr) + (timeLimit_ != nullptr) +
           (music_ != nullptr) + (combat_ != nullptr) + (fullVis_ != nullptr) +
           (lineOfSight_ != nullptr) + (lineOfFire_ != nullptr) +
           (soundFx_ != nullptr) + (videoClips_ != nullptr) +
           (turnSeparators_ != nullptr) + (autoSelect_ != nullptr) +
           (autoResolution_ != nullptr) + (scrollSpeed_ != nullptr) +
           (moveSpeed_ != nullptr) + (confirm_ != nullptr);
}

bool OptionsScreen::lineOfSightEnabled() const {
    return lineOfSight_ && lineOfSight_->enabled;
}
bool OptionsScreen::timeLimitEnabled() const {
    return timeLimit_ && timeLimit_->enabled;
}
bool OptionsScreen::turnSeparatorsEnabled() const {
    return turnSeparators_ && turnSeparators_->enabled;
}

}  // namespace cwg2
