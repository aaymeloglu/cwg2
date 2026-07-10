#pragma once

#include <memory>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "battle/battle_model.h"
#include "shell/screen.h"
#include "ui/widget.h"

namespace cwg2 {

// GamePhase::Briefing (Stage 5 Task 10.5): the pre-battle briefing shown
// between ScenarioSelectScreen's START and BattleScreen (battlefield.md
// "Flow"; game_phase.h's Briefing comment has the full RE citation trail —
// FULL_A.LBM backdrop, CLEADER.LBM/ULEADER.LBM commander portrait sheets,
// the scenario's own .FTD long text, and its .OVW map thumbnail).
//
// Receives the already-loaded BattleModel that ScenarioSelectScreen's START
// built (Task 10's pendingBattle handoff pattern) and hands it unchanged to
// BattleScreen on its OWN start click/Enter, so BACK/Escape back to the
// select screen costs nothing (no reload). Model ownership therefore moves
// out of this screen exactly once, on start; a second start click after that
// is a no-op (started_ guards it).
class BriefingScreen : public Screen {
public:
    explicit BriefingScreen(BattleModel model);

    GamePhase phase() const override { return GamePhase::Briefing; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // --- Test seams ---
    const BattleModel& model() const { return model_; }
    // The word-wrapped .FTD text (ftd.md's raw blob, paragraph-split on '\n'
    // after stripping '\r' -- see briefing_screen.cpp's wrapFtd for the
    // corpus evidence). Empty if the .FTD failed to load.
    const std::vector<std::string>& textLines() const { return lines_; }
    bool ftdLoaded() const { return ftdLoaded_; }
    int scrollLine() const { return scrollLine_; }
    bool started() const { return started_; }

    // Click geometry, exposed the way ScenarioSelectScreen exposes its own
    // (buttonRect precedent) so tests can synthesize clicks without
    // duplicating pixel literals.
    static Rect scrollButtonRect();
    static Rect startButtonRect();

private:
    void start(AppContext&);
    int visibleLineCount(const AppContext&) const;
    int maxScrollLine(const AppContext&) const;
    void clampScroll(const AppContext&);

    BattleModel model_;
    bool started_ = false;

    bool artLoaded_ = false;
    IndexedImage backdrop_;  // FULL_A.LBM

    bool confedPortraitLoaded_ = false;
    IndexedImage confedPortraits_;  // CLEADER.LBM sheet (top slot)
    bool unionPortraitLoaded_ = false;
    IndexedImage unionPortraits_;  // ULEADER.LBM sheet (bottom slot)

    bool ovwLoaded_ = false;
    IndexedImage ovw_;

    bool ftdLoaded_ = false;
    std::vector<std::string> lines_;
    int scrollLine_ = 0;
};

}  // namespace cwg2
