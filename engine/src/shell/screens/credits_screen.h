#pragma once

#include "assets/indexed_image.h"
#include "shell/screen.h"

namespace cwg2 {

// Number of credit pages: the CREDIT0.LBM … CREDIT5.LBM family in PICS (ui.md
// cites credit0.lbm as the first). Each LBM is a full 640×480 battle painting
// with the credit text bands baked into the art (verified against the oracle
// capture, re/oracle/02-credits.png) — so the screen is a plain page-flipper,
// no text drawn by code.
constexpr int kCreditsPageCount = 6;

// Seconds each credit page dwells before auto-advancing. Provenance: the
// original's GameIntroClass / ui_GameIntroWndProc (00431240) runs a 1 s
// WM_TIMER with a 6-tick countdown (DAT_00502400, init 6) — it advances the
// credit frame only every 6th tick, i.e. a 6 s dwell (re/notes/ui.md;
// shellflow.md row 2/T7). Pacing off 1 s instead would run credits 6× fast.
constexpr double kCreditsPageSeconds = 6.0;

// Timed page cursor for the credit screen: dwells secondsPerPage on each of
// pageCount pages, then reports finished(). Pure (no art, no SDL) so it
// unit-tests standalone. secondsPerPage must be > 0.
class CreditsPager {
public:
    CreditsPager(int pageCount, double secondsPerPage);
    void update(double dtSeconds);
    int page() const { return page_; }        // current page index, [0, pageCount);
                                               // 0 for the degenerate pageCount==0 case
    bool finished() const { return finished_; }  // ran past the last page's dwell

private:
    int pageCount_;
    double secondsPerPage_;
    int page_ = 0;
    double elapsed_ = 0.0;
    bool finished_ = false;
};

// The multi-page credit screen shown between the intro movies and the main menu
// (replaces the never-observed title screen — shellflow.md T3/T7). Auto-advances
// through the CREDIT*.LBM paintings every kCreditsPageSeconds; any real key or
// click ends the credits early; after the last page it ends on its own. Either
// way it requests GamePhase::MainMenu (the original's state_ChangePhase(0x3d6)).
// Each page installs its own palette (setMaster + style.resolve, screens
// invariant). Hard cuts between pages — no fades (oracle row 10).
class CreditsScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::Credits; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer& fb) override;

private:
    void loadPage(AppContext&, int page);
    CreditsPager pager_{kCreditsPageCount, kCreditsPageSeconds};
    IndexedImage art_;
    bool artLoaded_ = false;
    int shownPage_ = -1;
};

}  // namespace cwg2
