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
    ScenarioSelect,   // g_CurrentPhase 0x3e0/0x3e2: the parchment battle-select
                      // screen. WndProc FUN_004d6cb0 (a LoadSaveClass-family
                      // window); its WM_CREATE calls FUN_004d76a0, which loads
                      // BACKDRP5.LBM (full-screen parchment, blitted straight to
                      // the framebuffer in WM_PAINT) + STARTJ.LBM (the gold
                      // wells / flags / instruction panel / OPTIONS-BACK-START
                      // plate atlas). state_BuildPhaseControls case 0x3e0/0x3e2.
                      // WM_COMMAND 0x508 routes OPTIONS→0xbe dialog and START.
                      // (The old ui_ScenSelectDlg 0046f340 in scendlg.c is a
                      // separate Win32 list+description dialog — an editor/older
                      // picker, NOT this in-engine parchment screen; shellflow.md
                      // row 5 is ground truth. Task 18.)
    CampaignSelect,   // sibling parchment screen, g_CurrentPhase 0x3e3 (campaign select; battle
                      // select is 0x3e1 -- main-menu jump table 004dd8f0, pins-screens §0).
                      // Same window/atlas; single list + campaign painting. The battle-choice
                      // screen shares 0x3e3, told apart by [0x4ed188] (pins-screens §2.4): the port
                      // routes it here with ctx.campaign set and a pending choice.
    CampaignEnd,      // g_CurrentPhase 0x3db (004015f0): campaign end + "Battles Fought" summary
                      // (pins-screens §2.8). Stage 39.
    HospitalReport,   // g_CurrentPhase 0x3d8 (00401000 / 004013b0): the between-battles hospital
                      // report (re/export/stage40-evidence/pins-interlude.md §4, pins-screens §2.5).
                      // Its done click runs growth and opens the Armory. Stage 40.
    Armory,           // g_CurrentPhase 0x3da (ui_WeaponsWndProc 004cb650): the between-battles Armory
                      // (re/export/stage42-evidence/pins-armory-screen.md). Its done, after prompt 399,
                      // runs the reload into the next battle's briefing. The mid-battle Armory is a
                      // BattleScreen overlay, not this phase. Stage 42.
    // Stage 5 Task 10.5: the pre-battle briefing (battlefield.md "Flow").
    // NOT a distinct g_CurrentPhase in the original: two DIFFERENT click
    // sites, not one function gated twice. The scenario list's own START
    // (FUN_004589c0 -> FUN_004dde50 -> FUN_004ddc30) calls
    // state_ChangePhase(0x3e0) -- re-entering the SAME phase, which triggers
    // the overlay window's WM_CREATE (FUN_00449030, the ScenarioSelect
    // window's OWN "GenericWindowClass" child -- confirmed via
    // ui_GenericPanelWndProc 0042c660's `case 0x3e0: case 0x3e2:
    // FUN_00449030(...)`) and shows the briefing INSIDE g_CurrentPhase
    // 0x3e0/0x3e2. The briefing's OWN start button is a second, separate
    // click inside that overlay (FUN_00449030's WM_COMMAND wParam==3
    // handler): in 0x3e2, the shipped scenarios, it submits command G type 7,
    // which loads the .NSC (00449ba0 -> 00405080 -> 004bf710(0)); the 0x3e0
    // branch's FUN_004ddca0 -> FUN_0042c4a0 serves the unshipped .scn family.
    // Neither is a further phase-gated step.
    // (An earlier guess pinned g_CurrentPhase 0x3dd here -- WRONG: that phase
    // is ui_GeneralsWndProc 0042c8b0, a mid-battle "Reinforcements Report"
    // panel with side-by-side portraits at (0x1e6,0x96)/(0x21a,0x96) and its
    // own REINFRPT.LBM backdrop, unrelated to the briefing.) The port models
    // this overlay as its own GamePhase/Screen anyway, matching every other
    // screen's one-phase-per-Screen shape. Its music is MUSIC.TXT id 2,
    // Batcry_F (pins-screens §3, 0043cce0's 0x3e2 case; Stage 39).
    Briefing,
    Options,
    LoadSaveShell,    // LoadSaveClass window (ui_LoadSaveCreate 004d51d0)
    Battle,           // g_CurrentPhase 0x3a1: loader_ReadNscScenario 00405080
                      // (and the reload path 004057a0) both set phase 0x3a1
                      // unconditionally on scenario load, regardless of
                      // ScenarioInfo::firstPlayer — 0x3a0/0x3a1 are the
                      // side-0/side-1 turn-half phases (subsystem-map.md §3,
                      // state.md); g_CurrentPlayer (seeded from firstPlayer)
                      // tracks whose turn it actually is, separately from
                      // this phase bucket (docs/formats/scf.md
                      // "first_player side assignment"). Stage 5 Task 10:
                      // BattleScreen — scrollable battlefield, turn-open
                      // modal, no gameplay yet.
    Quit,
};

}  // namespace cwg2
