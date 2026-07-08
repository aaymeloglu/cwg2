#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "platform/framebuffer.h"  // Color

namespace cwg2 {

// Smacker's per-file Y-scale: the two scaled modes store each frame at half its
// display height and present it doubled — INTERLACE fills the gaps with blank
// scanlines, DOUBLE repeats each row. Both mean "show at 2× the stored height".
// (Our own names for SMK_FLAG_Y_*; keeps smacker.h out of this header.)
enum class YScaleMode { None, Interlace, Double };

// Height to present a Smacker frame at: storedHeight, doubled for the scaled
// modes. Pure — callers and tests need no open file. INTRO2.SMK is stored
// 400×148 with DOUBLE, so it presents 400×296; INTRO1.SMK is None → unchanged.
int smkDisplayHeight(int storedHeight, YScaleMode mode);

// Smacker (SMK2) video, wrapping vendored libsmacker so its C API stays out of
// callers. Frames are 8-bit indexed with a per-frame palette, matching the
// engine's rendering model. Move-only.
class SmkVideo {
public:
    struct AudioTrack {
        int sampleRate;
        int channels;
        int bitsPerSample;
    };

    explicit SmkVideo(const std::filesystem::path& path);  // throws on any failure
    ~SmkVideo();
    SmkVideo(SmkVideo&&) noexcept;
    SmkVideo& operator=(SmkVideo&&) noexcept;

    int width() const;
    int height() const;           // stored frame height (what pixels() carries)
    YScaleMode yScaleMode() const;
    int displayHeight() const;    // height(), doubled for the scaled Y-modes
    long frameCount() const;
    double fps() const;
    std::optional<AudioTrack> audioTrack() const;  // track 0; other tracks rejected at open

    // Decodes the next frame (first call decodes frame 0).
    // Returns false when the video is exhausted.
    bool nextFrame();
    const uint8_t* pixels() const;           // width()*height() palette indices
    std::array<Color, 256> palette() const;  // palette as of the current frame
    // track-0 PCM decoded with this frame; consumed — second call per frame returns empty
    std::vector<uint8_t> takeAudio();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace cwg2
