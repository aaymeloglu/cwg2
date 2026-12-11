#pragma once

#include <optional>

#include "ui/widget.h"

namespace cwg2 {

// The shell event for an SDL mouse button press (`down`) or release, or none. Only the left and right
// buttons map (UiEvent::rightButton); the middle and X buttons are dropped. No window procedure in the
// original handles 0x207..0x209 (WM_MBUTTON*): they go to DefWindowProc, so a middle click does nothing
// anywhere (pins-s52-input.md §1). A press carries isDouble from SDL's click count. Takes the raw SDL
// button index as an int so this header stays SDL-free.
std::optional<UiEvent> mouseButtonEvent(bool down, int sdlButton, int x, int y, int clicks);

// Whether an SDL button index is one the shell sees (left or right); mouseButtonEvent's filter.
bool isShellMouseButton(int sdlButton);

// Whether a press of this SDL button skips a movie: the left button only. video_SmackerWndProc
// (00404510) stops playback on 0x201, 0x100 and 0x102; a right or middle press goes to DefWindowProc,
// and the Smacker window covers the screen (00403aa0), so it gets every click (#290).
bool isMovieSkipButton(int sdlButton);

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

// Removes the queued SDL key, text and mouse-button events, keeping motion, the wheel and the rest: the
// port's 00486e30 (0x100..0x108) and 00486e70 (0x200..0x209 less WM_MOUSEMOVE), which state_ChangePhase
// (0043cce0) runs on both sides of a phase change (ScreenManager::setInputDrain, #294).
void discardQueuedInput();

// Drains SDL's event queue for one poll (the app loop is paused while a movie
// blocks -- video_PlaySmkFile's own private-pump contract, av.md): a genuine
// advance keydown (isAdvanceKey) or a left press (isMovieSkipButton) counts as a skip; a
// window close sets `quitRequested` AND counts as a skip (aborts the clip
// rather than leaving it playing under a closing window). Byte-identical
// logic previously duplicated between IntroScreen::update's own pollSkip
// lambda and main()'s ctx.playClip pollSkip lambda (Stage 7 Task 10 DRY
// fold) -- both call sites now call this instead. Declared SDL-free (matches
// isAdvanceKey's own header contract above); the .cpp includes <SDL.h>.
bool pollSkipEvents(bool& quitRequested);

}  // namespace cwg2
