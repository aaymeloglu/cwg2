#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "battle/battle_model.h"
#include "shell/screen.h"
#include "shell/screens/battle_title.h"
#include "ui/widget.h"
#include "ui/wood_style.h"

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
    std::string windowTitle(AppContext& ctx) override {
        return title_.format(ctx.paths, model_);
    }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // Command Tent "objectives report" reuse (Task 13): gameplay.md §4 pins
    // the tent's "objectives report" hotspot as REUSING this exact briefing
    // screen mid-battle. When this callback is set, the screen is a READ-ONLY
    // objectives view: start()/Enter do NOT hand off to Battle (which would
    // rebuild BattleScreen from this screen's own model COPY and discard live
    // battle progress), and start/Escape invoke this callback to return to the
    // Command Tent instead. Default nullptr = the normal pre-battle briefing,
    // so every existing briefing path/test is unchanged.
    void setObjectivesReportMode(std::function<void(AppContext&)> onClose) {
        objectivesOnClose_ = std::move(onClose);
    }

    // What the briefing names: the title, both leaders, the .FTD and the description= drawn when the
    // .FTD fails to load. The scenario's .SCF fields, except on a campaign's first battle, where the
    // original shows the .CMP's (briefingShown in briefing_screen.cpp has the addresses).
    struct Shown {
        std::string title;
        std::string rebLeaderName;
        int rebLeaderGfxId = 0;
        std::string unionLeaderName;
        int unionLeaderGfxId = 0;
        std::filesystem::path ftdDir;
        std::string ftdName;
        // The .CMP's text= (00471a30), read even when empty; the .SCF's is skipped when empty.
        bool campaignText = false;
        std::string description;
    };

    // --- Test seams ---
    const BattleModel& model() const { return model_; }
    const Shown& shown() const { return shown_; }
    // The word-wrapped .FTD text (ftd.md's raw blob, paragraph-split on '\n'
    // after stripping '\r' -- see briefing_screen.cpp's wrapFtd for the
    // corpus evidence), or the wrapped description= when the .FTD did not load.
    const std::vector<std::string>& textLines() const { return lines_; }
    bool ftdLoaded() const { return ftdLoaded_; }
    int scrollLine() const { return scrollLine_; }
    bool started() const { return started_; }

    // Click geometry, exposed the way ScenarioSelectScreen exposes its own
    // (buttonRect precedent) so tests can synthesize clicks without
    // duplicating pixel literals.
    static Rect scrollButtonRect();
    static Rect startButtonRect();
    // The .OVW preview's fixed box (Wave 3 fix, owner bug #1: code-exact,
    // see briefing_screen.cpp's kOvwRect citation) -- exposed so a test can
    // assert an oversized preview's scaled-to-fit destination stays inside
    // it without duplicating the literal.
    static Rect ovwRect();
    // The nameplate title's text-centering box (Wave 4 fix, owner bug: the
    // title rendered ~6px left of the original -- code-exact, see
    // briefing_screen.cpp's kNameplateTextRect citation) -- exposed so a
    // test can assert the RE-pinned literal without duplicating it.
    static Rect nameplateTextRect();
    // The scrolled .FTD text panel (kTextRect).
    static Rect textRect();

private:
    void start(AppContext&);
    int visibleLineCount(const AppContext&) const;
    int maxScrollLine(const AppContext&) const;
    void clampScroll(const AppContext&);

    BattleTitle title_;
    BattleModel model_;
    Shown shown_;  // chosen in enter()
    bool started_ = false;
    // Non-null iff this is the mid-battle Command Tent objectives-report reuse
    // (setObjectivesReportMode) -- redirects start/Escape back to the tent
    // instead of the pre-battle Battle handoff.
    std::function<void(AppContext&)> objectivesOnClose_;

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

    // Wood-bevel skin for the start button (FULL_A.LBM bakes no button art --
    // Task 13 flag; the oracle's start button is a gold-bevel raised button,
    // re/oracle/11-briefing-screen.png). Reuses the same style the battle
    // turn modal uses so the whole shell shares one wood button look.
    WoodStyle startStyle_;
};

}  // namespace cwg2
