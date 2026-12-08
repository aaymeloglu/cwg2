#include "shell/smk_player.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <memory>

#include "assets/smk_video.h"
#include "platform/audio_output.h"
#include "platform/hd_video_reader.h"
#include "platform/sdl_raii.h"

namespace cwg2 {

uint64_t videoFrameDeadline(long framesShown, double msPerFrame, uint64_t startTick,
                            uint64_t nowTick, long playedBytes, int bytesPerSec) {
    if (bytesPerSec <= 0)
        return startTick + uint64_t(double(framesShown) * msPerFrame);
    const double playedMs = double(playedBytes) * 1000.0 / double(bytesPerSec);
    const double wantMs = double(framesShown) * msPerFrame;
    if (playedMs >= wantMs) return nowTick;  // audio already past this frame — show now
    return nowTick + uint64_t(wantMs - playedMs);
}

namespace {

// Aspect-preserving destination rect that fits vw×vh centered in the renderer's
// output — letterboxes (bars) rather than stretching the movie.
//
// The dst must be sized in the coordinate space RenderCopy will interpret it in.
// The shell sets a 640x480 logical size on this shared renderer (so its 640x480
// framebuffer fills the HIGHDPI drawable and no green strip shows); while that is
// set, RenderCopy scales the dst from LOGICAL coords up to the drawable. Sizing
// off the physical output (SDL_GetRendererOutputSize) would then be rescaled a
// second time and the movie would render at scale× and clip to the top-left. So
// letterbox within the logical size when one is set, and fall back to the
// physical output only when it isn't (RenderGetLogicalSize yields 0,0 — e.g. a
// bare renderer with no logical size, as in tests).
SDL_Rect letterbox(SDL_Renderer* renderer, int vw, int vh) {
    int ow = 0, oh = 0;
    SDL_RenderGetLogicalSize(renderer, &ow, &oh);
    if (ow == 0 || oh == 0) SDL_GetRendererOutputSize(renderer, &ow, &oh);
    const double s = std::min(double(ow) / vw, double(oh) / vh);
    const int dw = int(vw * s), dh = int(vh * s);
    return SDL_Rect{(ow - dw) / 2, (oh - dh) / 2, dw, dh};
}

// av.md's combat-clip contract: centered at a size from the clip's OWN SMK
// size, never fitted to the screen (the original never shrinks either; every
// shipped combat clip is far smaller than the play area). The size is in the
// port's 640x480 logical units, times `scale` and the owner-ruled 3/2 below.
SDL_Rect centeredNative(SDL_Renderer* renderer, int vw, int vh, int scale) {
    int ow = 0, oh = 0;
    SDL_RenderGetLogicalSize(renderer, &ow, &oh);
    if (ow == 0 || oh == 0) SDL_GetRendererOutputSize(renderer, &ow, &oh);
    const Rect r = centeredNativeRect(ow, oh, vw, vh, scale);
    return SDL_Rect{r.x, r.y, r.w, r.h};
}

}  // namespace

// Wave 6 Task A owner ruling (smk_player.h's own centeredNativeRect citation
// has the full rationale): an ADDITIONAL 3/2 factor on the combat-clip dest
// size, on top of `scale`. Named/explicit (not folded into a literal `* 3 /
// 2` inline) so the deviation reads as one deliberate constant, not a stray
// magic ratio.
constexpr int kCombatClipScaleNum = 3;
constexpr int kCombatClipScaleDen = 2;

Rect centeredNativeRect(int outW, int outH, int vw, int vh, int scale) {
    const int dw = vw * scale * kCombatClipScaleNum / kCombatClipScaleDen;
    const int dh = vh * scale * kCombatClipScaleNum / kCombatClipScaleDen;
    return Rect{(outW - dw) / 2, (outH - dh) / 2, dw, dh};
}

SmkPlayResult playSmk(const std::filesystem::path& file, const std::filesystem::path& hdFile,
                      SDL_Renderer* renderer, std::function<bool()> pollSkip, bool nativeSize,
                      int scale) {
    SmkPlayResult result;

    std::unique_ptr<SmkVideo> video;
    try {
        video = std::make_unique<SmkVideo>(file);
    } catch (const std::exception& e) {
        // Missing or corrupt: the intro tolerates it (av.md). Report, don't throw.
        std::fprintf(stderr, "smk: %s — skipping\n", e.what());
        result.fileMissing = true;
        return result;
    }

    const int vw = video->width();
    const int dh = video->displayHeight(); // presentation height (Y-scale honored)

    // The pictures come from the HD replacement; the SMK keeps sound, pacing and size.
    std::unique_ptr<HdVideoReader> hd;
    sdl::TexturePtr texture;
    SDL_Rect dst{};
    if (renderer) {
        try {
            hd = std::make_unique<HdVideoReader>(hdFile);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "smk: %s — skipping\n", e.what());
            result.fileMissing = true;
            return result;
        }
        texture = sdl::createStreamingTexture(renderer, hd->width(), hd->height(),
                                              SDL_PIXELFORMAT_BGRA32, SDL_ScaleModeLinear);
        // Size from the SMK's DISPLAY size, not the HD frame: the clip keeps its
        // original place on screen (combat clips stay small, nativeSize) and the
        // Smacker Y-doubling the original honors (INTRO2 stored 400x148, shown
        // 400x296, shellflow.md port bug 1).
        dst = nativeSize ? centeredNative(renderer, vw, dh, scale) : letterbox(renderer, vw, dh);
        // Letterbox bars come from RenderClear, so pin the clear color to opaque
        // black rather than inheriting whatever the ambient draw color was.
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    }

    // Audio is optional: if the device won't open, fall back to wall-clock
    // pacing (bytesPerSec stays 0) rather than aborting the movie.
    std::unique_ptr<sdl::AudioOutput> audio;
    int audioBytesPerSec = 0;
    if (const auto t = video->audioTrack()) {
        try {
            audio = std::make_unique<sdl::AudioOutput>(t->sampleRate, t->channels,
                                                       t->bitsPerSample);
            audioBytesPerSec = t->sampleRate * t->channels * (t->bitsPerSample / 8);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "smk: audio unavailable (%s) — playing muted\n", e.what());
        }
    }

    const double msPerFrame = 1000.0 / video->fps();
    const uint64_t start = SDL_GetTicks64();
    long audioQueued = 0;  // total bytes handed to the device, for the drain clock
    long frame = 0;
    bool hdShort = false;  // reported the MP4 running out once already

    while (video->nextFrame()) {
        if (pollSkip && pollSkip()) {
            result.skipped = true;
            break;
        }
        if (audio) {
            const auto pcm = video->takeAudio();
            if (!pcm.empty()) {
                audio->queue(pcm.data(), pcm.size());
                audioQueued += long(pcm.size());
            }
            if (frame == 0) audio->pause(false);
        }
        if (renderer && texture) {
            // Same frame count by construction; should the MP4 run short, its last frame holds.
            if (hd->nextFrame()) {
                SDL_UpdateTexture(texture.get(), nullptr, hd->pixels(), hd->pitch());
            } else if (!hdShort) {
                std::fprintf(stderr, "smk: %s ran out at frame %ld of %ld (%s) — holding the last\n",
                             hdFile.string().c_str(), frame, video->frameCount(),
                             hd->failure().empty() ? "ended" : hd->failure().c_str());
                hdShort = true;
            }
            SDL_RenderClear(renderer);
            SDL_RenderCopy(renderer, texture.get(), nullptr, &dst);
            SDL_RenderPresent(renderer);
        }
        ++frame;

        const long playedBytes = audio ? audioQueued - long(audio->queuedBytes()) : 0;
        const uint64_t target = videoFrameDeadline(frame, msPerFrame, start, SDL_GetTicks64(),
                                                   playedBytes, audioBytesPerSec);
        while (true) {  // pace to the deadline, checking for a skip as we wait
            if (pollSkip && pollSkip()) {
                result.skipped = true;
                break;
            }
            const uint64_t now = SDL_GetTicks64();
            if (now >= target) break;
            SDL_Delay(Uint32(std::min<uint64_t>(target - now, 5)));
        }
        if (result.skipped) break;
    }

    // Let the last queued audio drain so a played-to-completion movie ends on
    // sound, not silence. The drain stays skippable: pollSkip runs each pass so
    // (a) the tail isn't unskippable, (b) a keypress here is consumed rather than
    // left queued for the next movie's first pollSkip to eat, and (c) a stalled
    // device can still be escaped. A skip cuts immediately (the device stops
    // with the AudioOutput dtor). Because every playback path drains events
    // through pollSkip, no stale event survives into a chained movie — so no
    // separate entry-time flush is needed.
    if (!result.skipped && audio) {
        while (audio->queuedBytes() > 0) {
            if (pollSkip && pollSkip()) {
                result.skipped = true;
                break;
            }
            SDL_Delay(20);
        }
    }
    return result;
}

}  // namespace cwg2
