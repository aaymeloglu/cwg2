#pragma once

namespace cwg2 {

// Whether an SDL_KEYDOWN counts as a genuine "advance/skip" keypress — the one
// rule shared by the intro movie skip-poll (smk_player via IntroScreen) and
// main()'s event translation, so both filter the same things:
//   - key auto-repeat (isRepeat): a held key must not fast-skip movies/pages;
//   - bare modifier keydowns (Shift/Ctrl/Alt/GUI/CapsLock/Mode): the macOS
//     screenshot chord (⌘⇧4) fires these on their own and must NOT skip a movie
//     or advance a screen (shellflow.md port bug 2).
// Takes the raw SDL_Keycode as an int so this header stays SDL-free and the
// predicate is unit-testable as pure logic.
bool isAdvanceKey(int sdlKeycode, bool isRepeat);

// Drains SDL's event queue for one poll (the app loop is paused while a movie
// blocks -- video_PlaySmkFile's own private-pump contract, av.md): a genuine
// advance keydown (isAdvanceKey) or a mouse-button press counts as a skip; a
// window close sets `quitRequested` AND counts as a skip (aborts the clip
// rather than leaving it playing under a closing window). Byte-identical
// logic previously duplicated between IntroScreen::update's own pollSkip
// lambda and main()'s ctx.playClip pollSkip lambda (Stage 7 Task 10 DRY
// fold) -- both call sites now call this instead. Declared SDL-free (matches
// isAdvanceKey's own header contract above); the .cpp includes <SDL.h>.
bool pollSkipEvents(bool& quitRequested);

}  // namespace cwg2
