#pragma once

#include <filesystem>

#include "assets/indexed_image.h"
#include "ui/win95_style.h"

namespace cwg2 {

// The themed dialogs use the same caption, button and focus geometry as Classic.
class ParchmentStyle final : public Win95Style {
public:
    explicit ParchmentStyle(const std::filesystem::path& picsDir);
    bool available() const { return !paper_.pixels.empty(); }
    void resolve(const std::array<Color, 256>& palette) override;
    void drawPanel(IndexedFramebuffer&, Rect) const override;

private:
    IndexedImage paper_;
    IndexedImage tile_;  // mapped to the most recent screen palette
};

}  // namespace cwg2
