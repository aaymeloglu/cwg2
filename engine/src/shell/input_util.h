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

}  // namespace cwg2
