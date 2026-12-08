#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>

#include "ui/widget.h"  // Rect, for centeredNativeRect's SDL-free test seam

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

// Plays one SMK to `renderer`, showing the pictures of its HD replacement
// `hdFile` (GameDataPaths::hdVideoFor: a Topaz upscale with the same frame
// count, decoded by HdVideoReader). The SMK still supplies everything else:
// the sound, the frame count and pacing, and the on-screen size. Frame N of
// the SMK shows frame N of the MP4, drawn with linear filtering into the rect
// the SMK's own size gives: its stored width at its Y-scale display height
// (SmkVideo::displayHeight doubles the Smacker Y-scaled modes; INTRO2 is
// stored 400×148, shown 400×296), centered at the renderer's output size.
// Pacing follows the audio clock when the file has a track
// (videoFrameDeadline), else the file's fps() wall-clock. pollSkip is called between and within frames;
// returning true stops playback (the caller decides what counts as a skip —
// typically any key or mouse click). Blocking is intentional: it mirrors the
// original's private pump (video_EnterVideoMode 00403aa0), and the shell's app
// loop simply doesn't run while a movie plays.
//
// `nativeSize`: false (default, the intro's own contract) letterbox-FITS the
// clip to the renderer's output, scaling UP a smaller clip to fill the screen
// (IntroScreen's own use — INTRO1/2 are authored to fill it). true renders the
// clip at its own native pixel size (SmkVideo::width()/displayHeight()),
// centered, unscaled — av.md's own combat-clip contract ("video_PlaySmkFile
// plays at its native resolution, centered, unscaled... an exact center-blit
// at the clip's own native size, not a fixed fraction of the screen"). Combat
// clips (272x204) are far smaller than the intro's own 400x300 and must NOT
// be stretched to fill a 640x480 output the way the intro is — Task 9's own
// shell wiring passes true for combat-clip playback.
//
// `scale` (nativeSize path only; Wave 4 fix): the port sets NO SDL logical
// size on the shared renderer (main.cpp's own citation there), so its 640x480
// LOGICAL content is displayed at `scale`x real output pixels everywhere else
// on screen (main.cpp's integerScaleFactor). "Native size" per the pin above
// means native to that logical content, not to raw output pixels — so a
// combat clip must ALSO be drawn at `scale`x or it reads too small relative
// to the rest of the UI (owner bug: the clip was the only on-screen element
// missing the multiplier). Ignored on the letterbox path (letterbox already
// fills the real output at whatever size that is). Default 1 keeps
// IntroScreen's own nativeSize=false call, and any nativeSize=true call that
// doesn't pass one, byte-identical to pre-fix behavior.
//
// A missing/corrupt SMK, or (with a renderer) an HD file that won't open — a
// Git LFS pointer before `git lfs pull` — returns {.fileMissing=true} without
// throwing, with a line on stderr; the intro skips such videos silently (the
// original tolerates missing videos, av.md). If the audio device won't open,
// playback continues muted on the wall clock (audio is optional in the shell).
// The movie draws to its own texture, so the caller's framebuffer palette is
// untouched (video_ExitVideoMode 004040f0 semantics fall out of the design —
// the next screen's enter() reinstalls its own palette).
//
// renderer == nullptr is decode-only: every SMK frame is decoded (audio still
// queued/paced) but nothing is drawn and `hdFile` is not opened, for headless
// "does it decode" checks.
SmkPlayResult playSmk(const std::filesystem::path& file, const std::filesystem::path& hdFile,
                      SDL_Renderer* renderer, std::function<bool()> pollSkip,
                      bool nativeSize = false, int scale = 1);

// Pure center-rect math for the nativeSize combat-clip path (av.md's
// video_PlaySmkFile pin: centered, unscaled, at the clip's own size —
// `centeredNativeRect`'s own header citation above has the `scale` rationale)
// — extracted so it's testable without an SDL renderer, the same shape as
// ui/widget.h's own fitRectDownscale. `outW`/`outH` is the destination
// surface size (real renderer output pixels); `vw`/`vh` the clip's own
// stored size; `scale` multiplies vw/vh before centering.
//
// OWNER RULING (binding, documented deviation, Wave 6 Task A): Andy
// playtested the Wave 4 native-size combat clip and ruled it still too
// small on screen — "make it maybe 50% larger." This deviates from the
// original's own true native-size draw [RE 00403d50, av.md:476-481] on
// purpose: the .cpp's own kCombatClipScaleNum/Den apply an ADDITIONAL 3/2
// factor on top of `scale` (the window's own integer scale), still
// centered — SDL stretches the streaming texture into whatever dest rect
// this returns, so a non-integer effective size is fine. ONLY this
// nativeSize combat-clip path changes; the intro's own letterbox-fit path
// (nativeSize=false) is untouched.
Rect centeredNativeRect(int outW, int outH, int vw, int vh, int scale);

}  // namespace cwg2
