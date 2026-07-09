#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>

// SDL-free header: the renderer is an opaque pointer so screens/tests can pull
// this in without <SDL.h> (and its main() shim). The .cpp includes SDL.
struct SDL_Renderer;

namespace cwg2 {

struct SmkPlayResult {
    bool skipped = false;      // pollSkip returned true before the video ended
    bool fileMissing = false;  // open/decode failed — caller skips or notices
};

// Wall-clock tick (ms) by which `framesShown` frames should be on screen.
// Lifted verbatim from cwg2tool's runVideo (Task 8 shaped it for this): with an
// audio track, video is slaved to the device's actual drain (playedMs from
// bytes-queued − bytes-still-queued) so the two never drift; without audio
// (bytesPerSec <= 0) it paces off `startTick` at the file's frame rate. Pure
// arithmetic, no SDL or global state — cwg2tool now calls this copy.
uint64_t videoFrameDeadline(long framesShown, double msPerFrame, uint64_t startTick,
                            uint64_t nowTick, long playedBytes, int bytesPerSec);

// Plays one SMK to `renderer` — own streaming texture at the video's stored
// frame size, presented at its Y-scale display height (SmkVideo::displayHeight
// doubles the Smacker Y-scaled modes; INTRO2 is stored 400×148, shown 400×296)
// centered and letterboxed at the renderer's output size, pacing off the audio
// clock when the file has a track (videoFrameDeadline) else the
// file's fps() wall-clock. pollSkip is called between and within frames;
// returning true stops playback (the caller decides what counts as a skip —
// typically any key or mouse click). Blocking is intentional: it mirrors the
// original's private pump (video_EnterVideoMode 00403aa0), and the shell's app
// loop simply doesn't run while a movie plays.
//
// A missing/corrupt file returns {.fileMissing=true} without throwing — the
// intro skips such videos silently (the original tolerates missing videos,
// av.md). If the audio device won't open, playback continues muted on the
// wall clock (audio is optional in the shell). Palette bracket: each frame's
// palette lives on the video's own texture; the caller's framebuffer palette is
// untouched (video_ExitVideoMode 004040f0 semantics fall out of the design —
// the next screen's enter() reinstalls its own palette).
//
// renderer == nullptr is decode-only: every frame is decoded (audio still
// queued/paced) but nothing is drawn, for headless "does it decode" checks.
SmkPlayResult playSmk(const std::filesystem::path& file, SDL_Renderer* renderer,
                      std::function<bool()> pollSkip);

}  // namespace cwg2
