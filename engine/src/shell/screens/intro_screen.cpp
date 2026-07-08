#include "shell/screens/intro_screen.h"

#include <SDL.h>

#include "shell/input_util.h"
#include "shell/screen_manager.h"
#include "shell/smk_player.h"

namespace cwg2 {

void IntroScreen::update(AppContext& ctx, double /*dtSeconds*/) {
    if (played_) return;
    played_ = true;

    // pollSkip drains SDL's event queue directly (the app loop is paused while a
    // movie blocks): a keydown or mouse-button press skips the current movie;
    // a window close quits the app and aborts the rest of the sequence.
    auto pollSkip = [&ctx]() -> bool {
        bool skip = false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_QUIT:
                    ctx.quitRequested = true;
                    skip = true;
                    break;
                case SDL_KEYDOWN:
                    // A bare modifier or auto-repeat is not a real skip — a
                    // ⌘⇧4 screenshot chord must not cut the movie (input_util).
                    if (isAdvanceKey(e.key.keysym.sym, e.key.repeat)) skip = true;
                    break;
                case SDL_MOUSEBUTTONDOWN:
                    skip = true;
                    break;
                default:
                    break;
            }
        }
        return skip;
    };

    // TODO(shellflow): filenames from main_RunIntro 004311d0 / av.md string at
    // 004f10ec ("intro1.smk"/"intro2.smk"); disk names are uppercase. Confirm
    // order and whether both always play in the oracle capture.
    for (const char* name : {"INTRO1.SMK", "INTRO2.SMK"}) {
        if (ctx.quitRequested) break;
        // Missing/corrupt videos come back {.fileMissing} and are skipped
        // silently; a per-movie skip stops this movie but the loop continues to
        // the next (TODO(shellflow): whole-sequence skip may be the real rule).
        playSmk(ctx.paths.videoDir() / name, ctx.renderer, pollSkip);
    }

    ctx.screens->requestPhase(GamePhase::Credits);
}

}  // namespace cwg2
