#pragma once

#include <functional>
#include <memory>
#include <string>

#include "shell/screen.h"

namespace cwg2 {

class NoticeBox;

// Owns the single active screen plus an optional modal notice box. Phase
// transitions are deferred to applyPending() (called once per frame) so a
// button callback can requestPhase() without destroying the widgets running
// under its own feet.
//
// requestPhase() and showNotice() are virtual so Tasks 17-21 can drive their
// screen tests through a RecordingScreenManager stub (null factory; records the
// requested phase / shown notice) without a real screen graph.
class ScreenManager {
public:
    using Factory = std::function<std::unique_ptr<Screen>(GamePhase)>;
    explicit ScreenManager(Factory f);
    virtual ~ScreenManager();

    virtual void requestPhase(GamePhase p);  // takes effect at applyPending()
    void applyPending(AppContext&);          // exit old -> enter new (+ music)
    Screen* current();

    // Modal notice: while open it swallows all events; OK (click), Enter, Space,
    // or Escape closes it. Screens wrap risky asset loads in try/catch and call
    // showNotice(ctx, e.what()) instead of crashing (spec Error handling).
    virtual void showNotice(AppContext&, const std::string& message);
    bool noticeOpen() const;

    void handleEvent(AppContext&, const UiEvent&);
    void update(AppContext&, double dt);
    void render(AppContext&, IndexedFramebuffer&);

private:
    Factory factory_;
    std::unique_ptr<Screen> current_;
    GamePhase pending_ = GamePhase::Intro;
    bool hasPending_ = false;
    std::unique_ptr<NoticeBox> notice_;
};

}  // namespace cwg2
