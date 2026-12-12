#include "shell/smk_player.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <memory>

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
    if (playedMs >= wantMs) return nowTick;  // audio already past this frame - show now
    return nowTick + uint64_t(wantMs - playedMs);
}

Rect letterboxRect(int outW, int outH, int vw, int vh) {
    int dw = outW;
    int dh = outH;
    if (double(outW) / vw <= double(outH) / vh) {
        dh = int(vh * (double(outW) / vw));
    } else {
        dw = int(vw * (double(outH) / vh));
    }
    return Rect{(outW - dw) / 2, (outH - dh) / 2, dw, dh};
}

namespace {

// Size in the coordinate space RenderCopy will interpret it in. The shell sets
// a 640x480 logical size on this shared renderer (so its 640x480 framebuffer
// fills the HIGHDPI drawable and no green strip shows); while that is set,
// RenderCopy scales dst from LOGICAL coords up to the drawable. Fall back to
// the physical output only when no logical size is set (e.g. a bare renderer
// in tests).
void rendererTargetSize(SDL_Renderer* renderer, int& ow, int& oh) {
    ow = 0;
    oh = 0;
    SDL_RenderGetLogicalSize(renderer, &ow, &oh);
    if (ow == 0 || oh == 0) SDL_GetRendererOutputSize(renderer, &ow, &oh);
}

SDL_Rect letterbox(SDL_Renderer* renderer, int vw, int vh) {
    int ow = 0, oh = 0;
    rendererTargetSize(renderer, ow, oh);
    const Rect r = letterboxRect(ow, oh, vw, vh);
    return SDL_Rect{r.x, r.y, r.w, r.h};
}

// av.md's combat-clip contract: centered at the clip's native size (272x204 for
// all 139 shipped combat clips), never fitted to the screen. The size is in the
// port's 640x480 logical units, times `scale` and the owner-ruled 3/2 below.
SDL_Rect centeredNative(SDL_Renderer* renderer, int vw, int vh, int scale) {
    int ow = 0, oh = 0;
    rendererTargetSize(renderer, ow, oh);
    const Rect r = centeredNativeRect(ow, oh, vw, vh, scale);
    return SDL_Rect{r.x, r.y, r.w, r.h};
}

// Keep roughly a quarter-second of PCM buffered ahead of the current video frame
// so SDL's audio queue never underruns while videoFrameDeadline paces off the
// device's actual drain.
constexpr double kAudioLeadSeconds = 0.25;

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

SmkPlayResult playSmk(const std::filesystem::path& videoFile, SDL_Renderer* renderer,
                      std::function<bool()> pollSkip, bool nativeSize, int scale) {
    SmkPlayResult result;

    std::unique_ptr<HdVideoReader> hd;
    try {
        hd = std::make_unique<HdVideoReader>(videoFile);
    } catch (const std::exception& e) {
        // Missing, corrupt, or Git LFS pointer: tolerate and skip (av.md).
        std::fprintf(stderr, "smk: %s - skipping\n", e.what());
        result.fileMissing = true;
        return result;
    }

    sdl::TexturePtr texture;
    SDL_Rect dst{};
    if (renderer) {
        texture = sdl::createStreamingTexture(renderer, hd->width(), hd->height(),
                                              SDL_PIXELFORMAT_BGRA32, SDL_ScaleModeLinear);
        // Combat clips (nativeSize) draw centered at the uniform 272x204 native
        // SMK size (times scale and the owner-ruled 3/2). Intros (!nativeSize)
        // letterbox from the HD frame's own dimensions, which already preserve
        // each intro's display aspect ratio (1440x1080 -> 640x480, 1458x1078 ->
        // 640x473 matching INTRO2's Y-doubled 400x296).
        dst = nativeSize ? centeredNative(renderer, kCombatClipWidth, kCombatClipHeight, scale)
                         : letterbox(renderer, hd->width(), hd->height());
        // Letterbox bars come from RenderClear, so pin the clear color to opaque
        // black rather than inheriting whatever the ambient draw color was.
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    }

    // Audio is optional: if the device won't open, fall back to wall-clock
    // pacing (bytesPerSec stays 0) rather than aborting the movie.
    std::unique_ptr<sdl::AudioOutput> audio;
    int audioBytesPerSec = 0;
    if (const auto t = hd->audioTrack()) {
        try {
            audio = std::make_unique<sdl::AudioOutput>(t->sampleRate, t->channels,
                                                       t->bitsPerSample);
            audioBytesPerSec = t->sampleRate * t->channels * (t->bitsPerSample / 8);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "smk: audio unavailable (%s) - playing muted\n", e.what());
        }
    }

    const double msPerFrame = 1000.0 / hd->fps();
    const uint64_t start = SDL_GetTicks64();
    long audioQueued = 0;  // total bytes handed to the device, for the drain clock
    long frame = 0;

    while (hd->nextFrame()) {
        if (pollSkip && pollSkip()) {
            result.skipped = true;
            break;
        }
        if (audio) {
            const double wantAudioSec = double(frame + 1) * msPerFrame / 1000.0 + kAudioLeadSeconds;
            const auto pcm = hd->readAudioUntil(wantAudioSec);
            if (!pcm.empty()) {
                audio->queue(pcm.data(), pcm.size());
                audioQueued += long(pcm.size());
            }
            if (frame == 0) audio->pause(false);
        }
        if (renderer && texture) {
            SDL_UpdateTexture(texture.get(), nullptr, hd->pixels(), hd->pitch());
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

    if (!hd->failure().empty()) {
        std::fprintf(stderr, "smk: %s stopped at frame %ld (%s)\n", videoFile.string().c_str(),
                     frame, hd->failure().c_str());
    }

    // Queue any trailing audio after the last video frame and let the audio
    // device drain so a played-to-completion movie ends on sound, not silence.
    if (!result.skipped && audio) {
        const auto tail = hd->readAudioUntil(-1.0);
        if (!tail.empty()) {
            audio->queue(tail.data(), tail.size());
            audioQueued += long(tail.size());
        }
        if (frame > 0) {
            while (audio->queuedBytes() > 0) {
                if (pollSkip && pollSkip()) {
                    result.skipped = true;
                    break;
                }
                SDL_Delay(20);
            }
        }
    }
    return result;
}

}  // namespace cwg2
