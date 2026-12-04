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
// The per-battle report-content WRITER was a BOUNDED DEAD END in state.md's RE
// pass (the ten row strings are Win32 STRINGTABLE resources loaded by id, no
// per-row layout table exists) -- so this port SYNTHESIZES the rows from the
// accumulators state.md's data-source table maps each row to, rather than
// porting a function that was never located.
struct ReportInputs {
    ReportMode mode = ReportMode::kMidBattle;

    // The per-side battle-cumulative loss accumulators (rules/battle_state.h's
    // LossTotals -- state.md's report data-source table). Some members are
    // live, some are honest zero-placeholders whose writers were NOT LOCATED
    // (supplyCaptured/weaponCostCaptured) -- rendered faithfully as 0, NOT
    // fabricated.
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

    // The graded SIDE (0=Confederate, 1=Union) -- the player's own
    // perspective. Selects the endgame win/defeat backdrop art; the row
    // VALUES stay per-side ([0]=Conf, [1]=Union) regardless.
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
    // "Turn X of Y" footer line (string id 231).
    const std::string& turnLine() const { return turnLine_; }
    ReportMode mode() const { return inputs_.mode; }
    // §11's two-stage dismissal ("dismissed by two clicks") for the endgame
    // report; the mid-battle casualty report has a single `done` button
    // (gameplay.md §4's capture). Two vs one, keyed off mode.
    int dismissClicksRequired() const { return inputs_.mode == ReportMode::kEndgame ? 2 : 1; }
    int dismissClicks() const { return dismissClicks_; }
    bool dismissed() const { return dismissed_; }

    // The backdrop LBM: HOSPITAL.LBM (mid-battle casualty, state.md:485) or the
    // win/defeat/draw scene keyed by side+category (state.md:211/338). Static
    // so a test can assert the selection without loading the art.
    static const char* backdropArtName(ReportMode mode, const std::optional<BattleGrade>& grade,
                                       int side);
    // The bottom-right `done` button (gameplay.md §4/§11). Reuses the shared
    // 0x3d* "next/done" rect id 0x367 (0x24e,0x1b7)-(0x271,0x1c9) that
    // battlefield.md's Task 10.5 already flagged (menu.md's Command Tent
    // section, code-exact).
    static Rect doneButtonRect();

private:
    void buildRows();
    void advanceDismiss(AppContext&);

    ReportInputs inputs_;
    std::vector<ReportRow> rows_;
    std::string headline_;
    std::string turnLine_;
    int dismissClicks_ = 0;
    bool dismissed_ = false;
    std::function<void(AppContext&)> onDismiss_;

    bool artLoaded_ = false;
    IndexedImage backdrop_;

    // The bottom `done`-band chrome + `done` button are drawn through the shared
    // wood-widget style (the same idiom the turn/resupply modals and menu bar
    // use), resolved against the backdrop's own palette in enter(). See render()
    // for the capture-45/59 fidelity citation.
    WoodStyle wood_;
};

}  // namespace cwg2
