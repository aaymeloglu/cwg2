#pragma once

#include <memory>
#include <optional>
#include <string>

#include "shell/screen_manager.h"

namespace cwg2::test {

// A ScreenManager stub for driving shell-screen tests (Tasks 17-21). It carries
// a null factory (never builds a real screen graph) and overrides the two
// virtuals a screen calls to route or report: requestPhase() and showNotice().
// It records what it was asked for instead of acting, so a test can fire a
// button and assert on lastRequested / noticeShown without a live app loop.
class RecordingScreenManager : public ScreenManager {
public:
    RecordingScreenManager()
        : ScreenManager([](GamePhase) { return std::unique_ptr<Screen>{}; }) {}

    void requestPhase(GamePhase p) override {
        lastRequested = p;
        ++requestCount;
    }
    void showNotice(AppContext&, const std::string& message) override {
        noticeShown = true;
        noticeText = message;
    }

    std::optional<GamePhase> lastRequested;
    int requestCount = 0;
    bool noticeShown = false;
    std::string noticeText;
};

}  // namespace cwg2::test
