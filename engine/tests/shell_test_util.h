#pragma once

#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

#include "shell/screen_manager.h"

namespace cwg2::test {

// RAII temp directory, lifted from game_set_test.cpp's pattern (that copy lives
// in an anonymous namespace, so the shell-screen tests get their own shared
// one here). Name is unique per process + call (pid + a process-wide counter)
// so `ctest -j` runs never collide; removed on destruction so a failed REQUIRE
// never leaks it.
class TempDir {
public:
    explicit TempDir(const std::string& label) {
        static std::atomic<int> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("cwg2_" + label + "_" + std::to_string(::getpid()) + "_" +
                 std::to_string(counter.fetch_add(1)));
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);  // best-effort; must not throw
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const { return path_; }
    std::filesystem::path operator/(const std::string& child) const {
        return path_ / child;
    }

private:
    std::filesystem::path path_;
};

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
    GamePhase previousPhase() const override { return cannedPrevious; }

    // The caller a screen under test should return to (Options reads this).
    GamePhase cannedPrevious = GamePhase::ScenarioSelect;
    std::optional<GamePhase> lastRequested;
    int requestCount = 0;
    bool noticeShown = false;
    std::string noticeText;
};

}  // namespace cwg2::test
