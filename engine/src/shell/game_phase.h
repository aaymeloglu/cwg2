#pragma once

namespace cwg2 {

// Port-side phase names with their original g_CurrentPhase (005f3dc0)
// counterparts where one exists (docs/re/subsystem-map.md §3; per-screen
// ground truth is the switch in state_BuildPhaseControls 0043d060). The
// original setup/summary screens live in 0x3d2-0x3e4; the exact constant for
// each shell screen is recorded as it is pinned during the screen tasks
// (re/notes/shellflow.md + resources.md). Task 6 pinned the runtime shell as
// the 0x7e splash + phase screens routed by ui_GenericPanelWndProc (0042c660)
// over 0x3d6-0x3e4; the per-screen constants get filled in as Tasks 16-21 build
// each screen.
enum class GamePhase {
    Intro,            // main_RunIntro 004311d0 (pre-phase; no g_CurrentPhase value)
    Credits,          // multi-page credit screen, GameIntroClass / ui_GameIntroWndProc
                      // 00431240; click/key → state_ChangePhase(0x3d6) = MainMenu
    MainMenu,         // g_CurrentPhase 0x3d6: TITLE.LBM + six buttons. Credits
                      // click → state_ChangePhase(0x3d6) (ui.md); the 0x3d6
                      // handler 004dcee0 loads titlebut.lbm/titlesel.lbm (the
                      // menu button art, re/export/strings.txt). The never-
                      // observed 0x7e splash (ui_TitleSplashDlgProc) is NOT this
                      // screen (shellflow.md row 3 / T3).
    ScenarioSelect,   // scendlg.c screens (ui_ScenSelectDlg 0046f340)
    CampaignSelect,
    Options,
    LoadSaveShell,    // LoadSaveClass window (ui_LoadSaveCreate 004d51d0)
    Quit,
};

}  // namespace cwg2
