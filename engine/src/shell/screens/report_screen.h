#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "rules/battle_state.h"  // LossTotals
#include "rules/turn.h"          // BattleGrade
#include "shell/screen.h"
#include "ui/wood_style.h"

namespace cwg2 {

// The ONE after-action report screen, parameterized between the mid-battle
// casualty report (Command Tent's "casualty report" hotspot, gameplay.md §4)
// and the endgame report (battle end, gameplay.md §11). state.md's "Report
// writer + screens" pass proved these are NOT two separate field-by-field
// builders: they share the same 10-row content synthesized from the SAME
// per-side accumulators, differing only in backdrop art, the endgame headline,
// and the ONE VP-row label. This class is that single writer.
enum class ReportMode { kMidBattle, kEndgame };

// One report row: the verbatim STRINGTABLE label + the two per-side integer
// values (columns "Conf." / "Union", both always shown regardless of which
// side the player commands -- gameplay.md §4/§11's captures show both columns).
struct ReportRow {
    std::string label;
    int conf = 0;
    int uni = 0;
};

// Everything the report renders from, assembled by the caller (BattleScreen)
// out of the live BattleState so this screen never reaches into rules/
// internals itself (the display-vs-state layering every other screen follows).
// The original paints the rows in 004306e0 (pins-vp.md §4.3) from the same
// accumulators; the ten labels are STRINGTABLE resources loaded by id.
struct ReportInputs {
    ReportMode mode = ReportMode::kMidBattle;

    // The per-side battle-cumulative loss accumulators (rules/battle_state.h's
    // LossTotals -- state.md's report data-source table). supplyCaptured is
    // 00494750's supply arm's running total (4947a8, #210).
    LossTotals losses;

    // The VP-hex row's two sources (004306e0, pins-vp.md §4.3), chosen BY MODE -- the one structural
    // difference between the two reports besides the backdrop/headline:
    //   controlledVpHexValue: 00430c70's live scan, the mid-battle "Value of Controlled Victory Hexes";
    //   vpFromHexes: [0x7d0fb8] pts_from_VPs, the endgame "Victory Points from Victory Hexes".
    // vpAccrued == [0x7d0fb0] g_BattleVpBySide: the "Victory Points" row in both modes.
    std::array<int, 2> controlledVpHexValue{};
    std::array<int, 2> vpFromHexes{};
    std::array<int, 2> vpAccrued{};

    // "Turn %d of %d" (string id 231) -- CONFIRMED source: g_CurrentTurn /
    // ui_ComputeTotalTurns(), the same pair state_CheckBattleEnd grades on.
    int turn = 1;
    int totalTurns = 1;
    // "Ending Time : %s on %s" (string id 232): the last turn's time and date
    // (gamedata/turn_schedule.h turnDateText). Mid-battle only.
    std::string endingTime;
    std::string endingDate;
    std::string title = Screen::kDefaultTitle;  // 0x3dc inherits battle status, 0x3d7 resets

    // The graded side (0=Confederate, 1=Union): g_CampaignSideFlag at the
    // battle's end (BattleScreen::resultSideFlag). Endgame only: selects the
    // win/defeat art, music and cursor; the row values stay per-side
    // ([0]=Conf, [1]=Union) regardless.
    int side = 0;

    // Endgame only: the graded outcome from turn.h's computeBattleOutcome. Its
    // `headline` is the verbatim sentence gameplay.md §11 pinned ("The
    // Confederacy has suffered a Major Defeat"). nullopt for the mid-battle
    // casualty report (no headline, no grading).
    std::optional<BattleGrade> grade;
};

// GamePhase::Battle overlay (owned by BattleScreen, NOT a ScreenManager phase):
// the mid-battle casualty report and the endgame report both leave the live
// BattleState intact underneath (the mid-battle one returns to the Command
// Tent; the endgame one routes on to the main menu). Routing is decoupled via
// setOnDismiss so this class stays testable in isolation and doesn't hard-code
// whether it returns to the tent or the menu.
class ReportScreen : public Screen {
public:
    explicit ReportScreen(ReportInputs inputs);

    // Invoked once the required dismiss click(s) have landed (see
    // dismissClicksRequired). BattleScreen wires this to requestPhase(MainMenu)
    // for the endgame report, or to reopening the Command Tent for the
    // mid-battle casualty report.
    void setOnDismiss(std::function<void(AppContext&)> cb) { onDismiss_ = std::move(cb); }

    GamePhase phase() const override { return GamePhase::Battle; }
    void enter(AppContext&) override;
    void handleEvent(AppContext&, const UiEvent&) override;
    void render(AppContext&, IndexedFramebuffer&) override;

    // --- Test seams ---
    // The ten rows in gameplay.md §4/§11's verbatim capture order.
    const std::vector<ReportRow>& rows() const { return rows_; }
    // The endgame headline (grade->headline); "" for the mid-battle report.
    const std::string& headline() const { return headline_; }
    // The footer lines "Turn X of Y" (string id 231) and "Ending Time : ..." (232). Both are drawn on the
    // mid-battle casualty report (0x3dc) only: 004306e0 skips them for the result screen 0x3d7 (430a6d
    // cmp g_CurrentPhase, 0x3dc; 430a77 jne). "" for the endgame report.
    const std::string& turnLine() const { return turnLine_; }
    const std::string& endingTimeLine() const { return endingTimeLine_; }
    std::string windowTitle(AppContext&) override { return inputs_.title; }
    ReportMode mode() const { return inputs_.mode; }
    // The endgame report is the per-battle result screen 0x3d7 (0042d020, pins-screens.md §2.2): stage 1
    // paints only the outcome art; the first click swaps to the faded `<art>2.LBM` and draws the report;
    // the second click dismisses. The mid-battle casualty report has a single `done` click.
    int dismissClicksRequired() const { return inputs_.mode == ReportMode::kEndgame ? 2 : 1; }
    int dismissClicks() const { return dismissClicks_; }
    bool dismissed() const { return dismissed_; }
    // True while the report text is drawn: always for the mid-battle report, stage 2 for the endgame.
    bool showsReport() const { return inputs_.mode == ReportMode::kMidBattle || dismissClicks_ >= 1; }
    const ReportInputs& inputs() const { return inputs_; }

    // The backdrop LBM. Mid-battle: GAMEOVER.LBM (0042cdd0, D4, #182). Endgame:
    // the outcome art 0042d020 picks by g_CampaignSideFlag and the outcome (pins-screens.md §2.2), with
    // the "2" suffix (00474f20 + "2.lbm", 0x4f0ee0) for stage 2. Static so a test can assert the
    // selection without loading the art.
    static std::string backdropArtName(ReportMode mode, const std::optional<BattleGrade>& grade, int side,
                                       bool secondStage = false);
    // The result screen's music, MUSIC.TXT ids 7-11 (0042d020 WM_CREATE, pins-screens.md §2.2/§3);
    // the mid-battle casualty report's is id 6, Taps (0043cce0 case 0x3dc).
    static const char* musicTrack(ReportMode mode, const std::optional<BattleGrade>& grade, int side);
    // The sprite-cursor frame enter() sets: the result screen's cursor id [0x583b40] by side and outcome
    // (0042d020 WM_CREATE, pins-screens.md §2.2), resolved through SpriteCursor::frameForCursorId; the
    // casualty report's hand (frame 0).
    static int cursorFrame(ReportMode mode, const std::optional<BattleGrade>& grade, int side);
    // The cursor id [0x583b40] for a Confederate-relative outcome (1..5, 3 a draw) and the side
    // (g_CampaignSideFlag), shared by the result screen (0042d020) and the campaign end (004019b0).
    static int resultCursorId(int outcome, int side);
    // The bottom-right `done` button (gameplay.md §4/§11). Reuses the shared
    // 0x3d* "next/done" rect id 0x367 (0x24e,0x1b7)-(0x271,0x1c9) that
    // battlefield.md's Task 10.5 already flagged (menu.md's Command Tent
    // section, code-exact).
    static Rect doneButtonRect();

private:
    void buildRows();
    void advanceDismiss(AppContext&);
    // Loads `name` as the backdrop and installs its palette (the 2 art fades through its own palette).
    void loadBackdrop(AppContext&, const std::string& name);

    ReportInputs inputs_;
    std::vector<ReportRow> rows_;
    std::string headline_;
    std::string turnLine_;
    std::string endingTimeLine_;
    int dismissClicks_ = 0;
    bool dismissed_ = false;
    std::function<void(AppContext&)> onDismiss_;

    bool artLoaded_ = false;
    IndexedImage backdrop_;
    std::optional<FontAtlas> heading_, body_;

    // The bottom `done`-band chrome + `done` button are drawn through the shared
    // wood-widget style (the same idiom the turn/resupply modals and menu bar
    // use), resolved against the backdrop's own palette in enter(). See render()
    // for the capture-45/59 fidelity citation.
    WoodStyle wood_;
};

}  // namespace cwg2
