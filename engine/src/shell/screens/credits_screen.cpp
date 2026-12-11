#include "shell/screens/credits_screen.h"

#include <exception>
#include <string>

#include "assets/lbm.h"
#include "render/blit.h"
#include "shell/screen_manager.h"

namespace cwg2 {

namespace {
// CREDIT0.LBM … CREDIT5.LBM in PICS, shown in numeric order (the original's
// GameIntroClass loads credit0.lbm at WM_CREATE and steps the frame each dwell).
std::string creditFile(int page) { return "CREDIT" + std::to_string(page) + ".LBM"; }
}  // namespace

CreditsPager::CreditsPager(int pageCount, double secondsPerPage)
    : pageCount_(pageCount), secondsPerPage_(secondsPerPage) {
    // An empty (or degenerate) page set has nothing to show — finish at once so
    // the screen falls straight through to the menu rather than hanging.
    if (pageCount_ <= 0 || secondsPerPage_ <= 0.0) finished_ = true;
}

void CreditsPager::update(double dtSeconds) {
    if (finished_) return;
    elapsed_ += dtSeconds;
    while (elapsed_ >= secondsPerPage_) {
        elapsed_ -= secondsPerPage_;
        if (page_ + 1 < pageCount_) {
            ++page_;
        } else {
            finished_ = true;  // last page's dwell elapsed — time to leave
            break;
        }
    }
}

void CreditsScreen::enter(AppContext& ctx) { loadPage(ctx, pager_.page()); }

void CreditsScreen::loadPage(AppContext& ctx, int page) {
    artLoaded_ = false;
    // Resolve the style against the live master before anything can draw: an
    // unresolved Win95Style is all-index-0 (screens invariant). This screen
    // paints no chrome, but the failure path's showNotice() needs a drawable
    // style; the success path re-resolves against the page's own palette.
    ctx.style.resolve(ctx.palette.master());
    try {
        art_ = loadLbm(ctx.paths.picsDir() / creditFile(page));
        artLoaded_ = true;
        ctx.palette.setMaster(art_.palette);  // each page carries its own palette
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        // Never crash on a bad asset: show the parser's message, fall back to
        // flat black behind the modal notice.
        ctx.screens->showNotice(ctx, e.what());
    }
    shownPage_ = page;
}

void CreditsScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // Any real key or click ends the credits early → main menu (the original
    // kills the timer and calls state_ChangePhase(0x3d6), ui.md). main() maps a
    // bare-modifier keydown (a ⌘⇧4 screenshot chord) to UiKey::None so it never
    // arrives, but it now DOES forward key auto-repeat (Task 21 repeat-gate) —
    // so filter a held key here, where the semantics are "advance/skip", to keep
    // the screenshot chord and a leaned-on key from ending the credits.
    // A right press does nothing: 00431240 ends the credits on 0x201 and the keys only (#290).
    const bool keyAdvance = e.type == UiEvent::KeyDown && !e.isRepeat;
    if (keyAdvance || (e.type == UiEvent::MouseDown && !e.rightButton))
        ctx.screens->requestPhase(GamePhase::MainMenu);
}

void CreditsScreen::update(AppContext& ctx, double dtSeconds) {
    // A corrupt page raised an error notice (loadPage → showNotice); freeze the
    // credits under the modal rather than auto-advancing beneath it — otherwise
    // the timer could reach the last page and carry the notice into MainMenu.
    if (ctx.screens->noticeOpen()) return;
    pager_.update(dtSeconds);
    if (pager_.finished()) {
        ctx.screens->requestPhase(GamePhase::MainMenu);
        return;
    }
    if (pager_.page() != shownPage_) loadPage(ctx, pager_.page());
}

void CreditsScreen::render(AppContext&, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, art_, 0, 0);
    else
        fb.clear(0);
}

}  // namespace cwg2
