#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>

#include "ui/widget.h"  // Rect, for letterboxRect/centeredNativeRect's SDL-free test seams

// SDL-free header: the renderer is an opaque pointer so screens/tests can pull
// this in without <SDL.h> (and its main() shim). The .cpp includes SDL.
struct SDL_Renderer;

namespace cwg2 {

// Uniform native display size of all 139 shipped combat clips (every combat
// VIDEO/*.SMK is 272x204; their HD MP4 upscales are 1440x1080). Used by the
// nativeSize combat-clip path so playback needs no SMK header.
constexpr int kCombatClipWidth = 272;
constexpr int kCombatClipHeight = 204;

struct SmkPlayResult {
    bool skipped = false;      // pollSkip returned true before the video ended
    bool fileMissing = false;  // the HD video failed to open (missing or Git LFS pointer)
};

// Wall-clock tick (ms) by which `framesShown` frames should be on screen.
// Lifted verbatim from cwg2tool's runVideo (Task 8 shaped it for this): with an
// audio track, video is slaved to the device's actual drain (playedMs from
// bytes-queued - bytes-still-queued) so the two never drift; without audio
// (bytesPerSec <= 0) it paces off `startTick` at the file's frame rate. Pure
// arithmetic, no SDL or global state - cwg2tool now calls this copy.
uint64_t videoFrameDeadline(long framesShown, double msPerFrame, uint64_t startTick,
                            uint64_t nowTick, long playedBytes, int bytesPerSec);

// Plays one HD video (`videoFile`, typically under <binDir>/video_hd/<STEM>.mp4,
// decoded by HdVideoReader) to `renderer` with its own audio track and frame rate,
// without touching the original CD's VIDEO/*.SMK files.
// Pacing follows the audio clock when the file has a track (videoFrameDeadline),
// else the file's fps() wall-clock. pollSkip is called between and within frames;
// returning true stops playback (the caller decides what counts as a skip -
// typically any key or mouse click). Blocking is intentional: it mirrors the
// original's private pump (video_EnterVideoMode 00403aa0), and the shell's app
// loop simply doesn't run while a movie plays.
//
// `nativeSize`: false (default, the intro's own contract) letterbox-FITS the
// clip's own aspect ratio to the renderer's output (INTRO1.mp4 is 1440x1080 ->
// 640x480; INTRO2.mp4 is 1458x1078 from its Y-doubled 400x296 display shape ->
// 640x473). true centers the clip at the combat clip's native size
// (kCombatClipWidth x kCombatClipHeight = 272x204, times `scale` and the
// owner-ruled 3/2 below), not stretched to fill the screen: av.md's combat-clip
// contract is "video_PlaySmkFile plays at its native resolution, centered,
// unscaled... not a fixed fraction of the screen"; the combat-clip wiring in
// main.cpp passes true.
//
// `scale` (nativeSize path only) multiplies the clip's size before centering.
// The shell sets a 640x480 logical size on the shared renderer, so the rect is
// in logical units and SDL scales it to the window; main.cpp passes 1.
// Ignored on the letterbox path.
//
// A missing/corrupt MP4 (including a Git LFS pointer before `git lfs pull`)
// returns {.fileMissing=true} without throwing, with a line on stderr; the intro
// skips such videos silently (the original tolerates missing videos, av.md). If
// the audio device won't open, playback continues muted on the wall clock (audio
// is optional in the shell). The movie draws to its own texture, so the caller's
// framebuffer palette is untouched (video_ExitVideoMode 004040f0 semantics fall
// out of the design - the next screen's enter() reinstalls its own palette).
//
// renderer == nullptr is decode-only: every video frame is decoded (audio still
// queued/paced) but nothing is drawn, for headless "does it decode" checks.
SmkPlayResult playSmk(const std::filesystem::path& videoFile, SDL_Renderer* renderer,
                      std::function<bool()> pollSkip, bool nativeSize = false, int scale = 1);

// Aspect-preserving letterbox rect fitting vw x vh centered inside outW x outH.
Rect letterboxRect(int outW, int outH, int vw, int vh);

// Pure center-rect math for the nativeSize combat-clip path (av.md's
// video_PlaySmkFile pin: centered, unscaled, at the clip's own size -
// `centeredNativeRect`'s own header citation above has the `scale` rationale)
// - extracted so it's testable without an SDL renderer, the same shape as
// ui/widget.h's own fitRectDownscale. `outW`/`outH` is the destination size
// (the renderer's logical size, else its output size); `vw`/`vh` the clip's
// native width and height; `scale` multiplies vw/vh before centering.
//
// OWNER RULING (binding, documented deviation, Wave 6 Task A): Andy
// playtested the Wave 4 native-size combat clip and ruled it still too
// small on screen - "make it maybe 50% larger." This deviates from the
// original's own true native-size draw [RE 00403d50, av.md:476-481] on
// purpose: the .cpp's own kCombatClipScaleNum/Den apply an ADDITIONAL 3/2
// factor on top of `scale` (the window's own integer scale), still
// centered - SDL stretches the streaming texture into whatever dest rect
// this returns, so a non-integer effective size is fine. ONLY this
// nativeSize combat-clip path changes; the intro's own letterbox-fit path
// (nativeSize=false) is untouched.
Rect centeredNativeRect(int outW, int outH, int vw, int vh, int scale);

}  // namespace cwg2
