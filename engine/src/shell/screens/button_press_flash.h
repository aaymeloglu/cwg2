#pragma once

#include <cassert>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "ui/widget.h"  // UiEvent

namespace cwg2 {

struct AppContext;

// audio_PlayButtonFeedback's (00485090) timing: its caller's Butpress first, then the pressed sprite for
// 60 ms and the normal sprite for 60 ms (two util_DelayMs(0x3c) spins), then the caller's action
// (re/export/stage50-evidence/pins-s50-hud.md). The original blocks its thread for those 120 ms and handles
// what arrived meanwhile afterwards. The port's screens are update-driven, so this holds the action and the
// input, and its owner freezes its own update until the flash finishes (ArmoryScreen's 004cf760 flash is
// the same shape, and uses this class).
class ButtonPressFlash {
public:
    using Effect = std::function<void(AppContext&)>;
    static constexpr double kFrameMs = 60;  // util_DelayMs(0x3c)

    // One press at a time: input is held while one runs, so nothing can start another.
    void start(int button, Effect effect) {
        assert(!active());
        button_ = button;
        elapsedMs_ = 0;
        effect_ = std::move(effect);
        queued_.clear();
    }
    bool active() const { return button_ >= 0; }
    int button() const { return button_; }
    // The pressed sprite shows for the first 60 ms; the button's resting art for the second.
    bool pressedShowing() const { return active() && elapsedMs_ < kFrameMs; }
    // Input that arrives during the flash, handled after the action.
    void defer(const UiEvent& e) { queued_.push_back(e); }

    struct Finished {
        Effect effect;
        std::vector<UiEvent> queued;
    };
    // Advances the clock; once the 120 ms are up, ends the flash and hands back the action and the input.
    std::optional<Finished> advance(double dtSeconds) {
        if (!active()) return std::nullopt;
        elapsedMs_ += dtSeconds * 1000.0;
        if (elapsedMs_ < 2 * kFrameMs) return std::nullopt;
        Finished done{std::move(effect_), std::move(queued_)};
        button_ = -1;
        effect_ = nullptr;
        queued_.clear();
        return done;
    }

private:
    int button_ = -1;
    double elapsedMs_ = 0;
    Effect effect_;
    std::vector<UiEvent> queued_;
};

}  // namespace cwg2
