#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace cwg2 {

// Sequential frame reader for the HD replacement videos (engine/data/video_hd/<STEM>.mp4, Topaz
// upscales of VIDEO/<STEM>.SMK with the same frame count). Decodes with AVFoundation (macOS), no SDL.
// Each nextFrame() exposes one decoded frame as 32-bit BGRA (bytes B, G, R, A), top row first; rows
// may be padded, so read them with pitch(). The pointer stays valid until the next nextFrame() or
// destruction. Audio tracks are ignored: playSmk takes sound and pacing from the SMK itself.
class HdVideoReader {
public:
    // Throws std::runtime_error if the file can't be opened as a video, e.g. it is missing or is
    // still a Git LFS pointer (run `git lfs pull`).
    explicit HdVideoReader(const std::filesystem::path& file);
    ~HdVideoReader();
    HdVideoReader(const HdVideoReader&) = delete;
    HdVideoReader& operator=(const HdVideoReader&) = delete;

    int width() const;
    int height() const;

    // Decodes the next frame; false once the video has no more. A decode error, or a frame whose size
    // differs from the first, also ends it, with the reason in failure().
    bool nextFrame();
    const uint8_t* pixels() const;
    int pitch() const;  // bytes per row of pixels()
    const std::string& failure() const;  // why nextFrame() stopped early; empty at a clean end

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace cwg2
