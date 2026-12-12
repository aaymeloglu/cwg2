#pragma once

#include "shell/screen.h"

namespace cwg2 {

// The two intro movies (INTRO1.mp4 then INTRO2.mp4 from paths.hdVideoDir(),
// matching main_RunIntro 004311d0 / av.md), played back-to-back on first
// update(), then hands off to Credits. playSmk blocks, so the whole sequence
// runs inside one update() call - the app loop is paused meanwhile, matching
// the original's private pump. The first key/click aborts the whole sequence.
class IntroScreen : public Screen {
public:
    GamePhase phase() const override { return GamePhase::Intro; }
    void enter(AppContext&) override {}
    // Skip is handled inside playSmk's pollSkip (it drains SDL events directly),
    // so nothing routes through the normal event path while a movie plays.
    void handleEvent(AppContext&, const UiEvent&) override {}
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer& fb) override { fb.clear(0); }

private:
    bool played_ = false;
};

}  // namespace cwg2
