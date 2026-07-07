#include "shell/screens/title_screen.h"

#include <exception>

#include "assets/lbm.h"
#include "render/blit.h"
#include "shell/screen_manager.h"

namespace cwg2 {

namespace {
// The port's build tag, drawn subtly in the corner — a nod to the original's
// WM_INITDIALOG writing a version string into static control 3000
// (ui_TitleSplashDlgProc, ui.md). Not a fidelity requirement.
constexpr const char* kVersionTag = "CWG2 port — stage 4";
}  // namespace

void TitleScreen::enter(AppContext& ctx) {
    artLoaded_ = false;
    // Every screen's enter() MUST resolve the style before anything chrome-drawn
    // can appear: Win95Style is all-index-0 until resolve() runs, so an
    // unresolved style paints index-0-on-index-0 — an invisible NoticeBox that
    // still swallows input. Resolve against the live master (the startup gray
    // ramp) up front so the failure path below has a drawable notice; the
    // success path re-resolves against the art palette.
    ctx.style.resolve(ctx.palette.master());
    try {
        art_ = loadLbm(ctx.paths.picsDir() / "TITLE.LBM");
        artLoaded_ = true;
        // Install the art's own palette, then re-resolve the Win95 chrome colors
        // against it so any overlaid text/notice picks matching indices.
        ctx.palette.setMaster(art_.palette);
        ctx.style.resolve(ctx.palette.master());
    } catch (const std::exception& e) {
        // Never crash on a bad asset: show the parser's message; render() falls
        // back to flat black behind the modal notice.
        ctx.screens->showNotice(ctx, e.what());
    }
    // TODO(shellflow): title music track unknown — leave silent for now
    // (ctx.music stays untouched). The oracle capture (row 12) names it.
}

void TitleScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    // TODO(shellflow): press-any-key/click to advance is the RE-evidence default;
    // confirm the exact trigger (and any timed auto-advance) in the capture.
    if (e.type == UiEvent::KeyDown || e.type == UiEvent::MouseDown)
        ctx.screens->requestPhase(GamePhase::MainMenu);
}

void TitleScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (artLoaded_)
        blitImage(fb, art_, 0, 0);
    else
        fb.clear(0);

    if (ctx.smallFont) {
        const int w = ctx.smallFont->textWidth(kVersionTag);
        const int x = IndexedFramebuffer::kWidth - w - 4;
        const int y = IndexedFramebuffer::kHeight - ctx.smallFont->height() - 3;
        // disabled-text color = nearest to gray in the art palette; subtle.
        ctx.smallFont->drawText(fb, x, y, kVersionTag, ctx.style.textColor(false));
    }
}

}  // namespace cwg2
