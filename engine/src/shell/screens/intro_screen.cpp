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

    // Two intro movies (main_RunIntro 004311d0 / av.md 004f10ec
    // "intro1.smk"/"intro2.smk"; disk names uppercase). Play back-to-back, but
    // the FIRST advance-key/click aborts the WHOLE sequence to credits rather
    // than only skipping the current movie: a player pressing on the first
    // movie expects to move on, not to be shown the second one (owner
    // playtest). A movie that ENDS on its own (skipped=false) falls through to
    // the next; a missing/corrupt one comes back {.fileMissing} and is skipped
    // silently without counting as a user skip.
    for (const char* name : {"INTRO1.SMK", "INTRO2.SMK"}) {
        if (ctx.quitRequested) break;
        const SmkPlayResult r = playSmk(ctx.paths.videoDir() / name, ctx.renderer, pollSkip);
        if (r.skipped) break;  // user skip (or quit) ends the sequence here
    }

    ctx.screens->requestPhase(GamePhase::Credits);
}

}  // namespace cwg2
