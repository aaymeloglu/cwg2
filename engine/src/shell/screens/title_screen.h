#pragma once

#include "assets/indexed_image.h"
#include "shell/screen.h"

namespace cwg2 {

// The title/splash screen (template 0x7e, ui_TitleSplashDlgProc 0041a4c0). Shows
// TITLE.LBM full-screen with its own palette; any key or click advances to the
// main menu. TODO(shellflow): the exact advance trigger, whether credits
// auto-cycle here (GameIntroClass ui_GameIntroWndProc 00431240 steps a credit
// frame every ~6s), and the title music track are unconfirmed pending the Task 1
// oracle capture — the RE-evidence defaults are: press-any-key to advance, no
// credits cycle, no music yet.
//
// Art choice: TITLE.LBM (iso/CWG2DATA/PICS, 640×480 8-bit) — the only PICS asset
// literally named for the title. Template 0x7e embeds its splash as PE bitmap
// #105 (resources.md), which the port does not extract; TITLE.LBM is the
// on-disk equivalent. TODO(shellflow): confirm against the oracle that the
// title screen shows this art and not MAINSCRN.LBM.
class TitleScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::Title; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer& fb) override;
    // TITLE.LBM's cycle range (indices 0x48–0x4b) holds four muted blue-grays
    // — plausibly a subtle shimmer range but not an obvious bright ramp, so no
    // cycling for now. TODO(shellflow): the oracle capture (row 11) settles
    // whether the title shimmers.
    bool wantsPaletteCycle() const override { return false; }

private:
    IndexedImage art_;
    bool artLoaded_ = false;
};

}  // namespace cwg2
