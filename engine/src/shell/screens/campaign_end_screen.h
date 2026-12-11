#pragma once

// Stage 39 PR 1 lane C: the campaign end / "Battles Fought" screen (0x3db, pins-screens §2.8).

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "rules/campaign_run.h"
#include "shell/screen.h"
#include "shell/ui_widget_list.h"
#include "ui/font_atlas.h"
#include "ui/widget.h"

namespace cwg2 {

// What the campaign end paints, taken from the run (CampaignRun) when the screen is built, so the
// screen and its tests never reach into the advance.
struct CampaignEndInputs {
    int side = 0;   // the human's side (g_CampaignSideFlag), 0 = Confederate
    int grade = 3;  // the campaign grade 004019b0 stores in g_BattleOutcome: side-absolute, 1 = Conf Major
    std::vector<CampaignBattleRecord> history;     // 0x7d0fd4 names / 0x7d235c outcomes
    std::array<int, 2> killed{}, wounded{}, vp{};  // 4ed170 / 4ed178 / 4ed180, by side
};

// The inputs for `run`: its side, history and totals, and campaignGrade(run).
CampaignEndInputs campaignEndInputs(const CampaignRun& run);

// GamePhase::CampaignEnd (g_CurrentPhase 0x3db, 004015f0). WM_CREATE (004019b0) grades the
// campaign, picks the `*3` art and the music, and builds the summary (00401c40). WM_PAINT draws the
// art, the scroll arrows, the uppercase "<side> <outcome>" headline (grade != 3) and the summary
// (00402010 → 004d6130). The arrows (kind 5, UiWidgetList) step the summary on the press and repeat
// while held. Any click off the arrows (004015a0's test), or done, leaves for the main menu, which
// ends the campaign.
class CampaignEndScreen : public Screen {
public:
    explicit CampaignEndScreen(CampaignEndInputs inputs);

    GamePhase phase() const override { return GamePhase::CampaignEnd; }
    void enter(AppContext&) override;
    void exit(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void update(AppContext&, double dtSeconds) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // --- Pure pieces (tests) ---
    // 004019b0's art: rebwin3 / rebdef3 / unonwin3 / unondef3 / draw3 by grade and side.
    static const char* artName(int grade, int side);
    // 004019b0's music id 7..11 through MUSIC.TXT (Batlhymn, Dixie, Johnysad x3).
    static const char* musicTrack(int grade, int side);
    // 00430fc0: the outcome label for a side-absolute grade, from `side`'s view.
    static std::string outcomeLabel(int grade, int side);
    // The headline, uppercased ("CONFEDERATE MAJOR VICTORY"); empty for a draw (grade 3).
    static std::string headline(int grade, int side);
    // 00401c40's summary text, with its tabs and newlines.
    static std::string summaryText(const CampaignEndInputs& inputs);

    // The 0x4eb3e0 scroll arrows, and the summary's paint rect 0x4eb430.
    static Rect upArrowRect();
    static Rect downArrowRect();
    static Rect textRect();

    // --- Test seams ---
    int scrollLine() const { return scroll_; }
    int lineCount() const { return scrollLineCount_; }
    static int visibleLines();

private:
    bool canScrollUp() const { return scroll_ != 0; }                              // 00401980
    bool canScrollDown() const { return scroll_ + visibleLines() < lineCount(); }  // 00401990
    void leave(AppContext&);
    void command(int id);  // the WndProc's 0x508 for the arrows

    CampaignEndInputs inputs_;
    std::string text_;
    int scrollLineCount_ = 0;  // 004d63b0
    std::vector<std::string> lines_;  // painted lines may break earlier (#200)
    int scroll_ = 0;                  // [0x501708], lines skipped from the top
    bool left_ = false;
    UiWidgetList widgets_;

    bool artLoaded_ = false;
    IndexedImage art_;
    std::optional<IndexedImage> arrows_;   // MOUSE01.LBM (the 0x5f3dc4 sheet)
    std::optional<FontAtlas> font_;        // [0x5f2904]
};

// The GamePhase::CampaignEnd factory case (main.cpp and the menu-flow e2e share it).
std::unique_ptr<Screen> makeCampaignEndScreen(const AppContext& ctx);

}  // namespace cwg2
