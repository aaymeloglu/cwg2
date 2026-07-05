#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "platform/framebuffer.h"  // Color

namespace cwg2 {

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
    int height() const;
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
