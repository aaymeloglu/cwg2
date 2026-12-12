#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cwg2 {

// Sequential frame and audio reader for the HD videos (engine/data/video_hd/<STEM>.mp4, Topaz
// upscales of VIDEO/<STEM>.SMK with matching frame count, fps, and audio). Decodes with
// AVFoundation (macOS), no SDL. Each nextFrame() exposes one decoded frame as 32-bit BGRA
// (bytes B, G, R, A), top row first; rows may be padded, so read them with pitch(). The pointer
// stays valid until the next nextFrame() or destruction. Audio, when present, decodes to 16-bit
// signed little-endian interleaved PCM via readAudioUntil().
class HdVideoReader {
public:
    struct AudioTrack {
        int sampleRate;
        int channels;
        int bitsPerSample;  // 16 (signed little-endian PCM)
    };

    // Throws std::runtime_error if the file can't be opened as a video, e.g. it is missing or is
    // still a Git LFS pointer (run `git lfs pull`).
    explicit HdVideoReader(const std::filesystem::path& file);
    ~HdVideoReader();
    HdVideoReader(const HdVideoReader&) = delete;
    HdVideoReader& operator=(const HdVideoReader&) = delete;

    int width() const;
    int height() const;
    double fps() const;
    std::optional<AudioTrack> audioTrack() const;

    // Decodes the next frame; false once the video has no more. A decode error, or a frame whose size
    // differs from the first, also ends it, with the reason in failure().
    bool nextFrame();
    const uint8_t* pixels() const;
    int pitch() const;  // bytes per row of pixels()
    const std::string& failure() const;  // why nextFrame() stopped early; empty at a clean end

    // Decodes 16-bit signed little-endian PCM from the audio track until at least `upToSeconds` of
    // audio has been decoded since open (or until audio EOF when `upToSeconds < 0`). Returns empty
    // if the file has no audio track or audio is already exhausted.
    std::vector<uint8_t> readAudioUntil(double upToSeconds);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace cwg2
