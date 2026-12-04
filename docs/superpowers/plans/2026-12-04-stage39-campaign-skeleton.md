# Stage 39 (campaign PR 1): playable campaigns

Andy, 2026-12-04: full campaigns including the Armory, as three PRs. This is PR 1; scope agreed in chat.
PR 2 carries the army between battles (merge, growth, hospital report); PR 3 is the Armory.

Process of record: `CLAUDE.md`. Pins (committed, cite by section): `re/export/stage39-evidence/`
`pins-flow.md`, `pins-screens.md`, `pins-sweep.md`, `pins-army.md`, `pins-armory-size.md`.

## Scope

In:
- Campaign select START with the side choice; battle 1's briefing; the battle.
- Battle end in a campaign: the string-651 save prompt, then the result screen.
- Result screen two-stage art and music (all battles); its second click advances the campaign.
- Next battle, battle-choice screen, or campaign end, by the original's `.BTL` rules.
- Campaign end screen: Battles Fought summary and the campaign grade.
- Campaign state in the native save; a save made during a campaign battle resumes the campaign.
- #176: a headless driver that plays both seats to a battle's end and chains campaign battles.
- Rulings: #179 (All West cell reads `EC 3Vicks5`), #180 (reset totals and history at campaign start),
  the port's endgame movie removed (the original never plays it: `00458ec0` is reached only from the
  dead `00458d30`, pins-flow headline 2).
- Screen fixes: select-screen flag slot and `.MRT` origin (pins-screens D1, D2), START refusal as
  modal 0x66 (D6), phase labels and briefing music Batcry_F (D5).

Out (PR 2): roster merge `004aa7d0` and the map-only load `004057a0`, growth `004aab80`, leader heal and
the hospital report `004ab480` / 0x3d8, `004adf70`, the Hospital Report menu item. Out (PR 3): the Armory
0x3da and the captured-weapons money. Filed instead of ported: D4 (mid-battle report backdrop), #181.

PR 1's known gap, stated in the PR: every campaign battle loads its scenario fresh, and the result
screen leads straight to the next briefing (no hospital report, no Armory stop).

## Seam (committed by the coordinator before the lanes fork)

- `engine/src/rules/campaign_run.h`: the headless campaign contract (`CampaignRun`, the advance).
- `engine/src/shell/campaign_flow.h`: shell routing contract (begin, stage a battle, continue).
- `engine/src/shell/headless_battle.h`: placeholder for the #176 driver.
- `engine/src/shell/screens/campaign_end_screen.h`: placeholder.
- `AppContext::campaign` (`shell/screen.h`), `GamePhase::CampaignEnd` (`shell/game_phase.h`),
  every new source and test file already listed in `engine/CMakeLists.txt` (stubs compile).

A lane may extend a seam header it owns. A change to a header another lane consumes is told to the
coordinator, who relays it.

## Lanes

Three lanes, separate worktrees, forked from the seam commit. Small conflicts in `main.cpp` (A's CLI,
C's factory case) are expected; the coordinator resolves them.

### Lane A — headless campaign model, save, driver

Files: `rules/campaign_run.*`, `gamedata/campaign.*`, `shell/save_file.*`, `shell/headless_battle.*`,
`shell/screens/load_save_screen.cpp` (restore wiring), `main.cpp` (CLI flags), their tests,
`re/notes/deviations.md` (#179, #180 rows), `docs/formats/btl.md`.

A1. **`.BTL` sections and the advance.** `BattleTable` keeps each row's `#Battle<n>` section and file
order (the parser drops markers today). Implement `campaign_run.cpp`.
- Facts: pins-flow §3.1–§3.3 (seek `#Battle<max(1,n)>`; case-insensitive prefix match of the current
  stem from that marker to EOF; blank-`current` rows skipped; the column; `004aa150`'s won/lost rule,
  a draw counts as won for both; `EC` token rules; exact `EC`/`LC`/`WC` ends; >1 token is a choice),
  G2 (`side == 0 ? tier : 6 − tier`), §7 (what accumulates), headline 6 (end grade: mean of the history
  columns against 1.5/2.5/3.5/4.5), headline 7 (history keyed by full name; a repeat overwrites).
- #179: the one cell (`ALLWEST.BTL` `#Battle9` row `2Vicks5`, Union Major) reads `EC 3Vicks5`. Correct it
  where the table is read, keyed narrowly, with the `DEVIATION (#179)` comment.
- #180: `startCampaign` clears totals and history; `DEVIATION (#180)` comment.
- The end-grade mean: check its rounding and the side it is expressed in against `004019b0` bytes
  (one pass), since the summary screen prints it.
- `kNotFound` (no shipped path after #179): the shell shows a notice and returns to the main menu.

A2. **Corpus walk.** `tests/campaign_corpus_test.cpp`: every campaign, both sides, every outcome column,
walked over (battleNum, stem) states. Every reached stem has NSC/SCF/ORG/LDR/UDT; no `kNotFound`; the
state and choice counts equal `btl_walk.py`'s output (run the script, pin its numbers in the test, and
record that #179 changes the All West count by the dead end it removes).

A3. **Campaign block in the native save.** Version 6, a `[campaign]` section: `.CMP` file name, side,
battleNum, current stem, history, totals. Older versions load as standalone. Restore sets
`ctx.campaign` on both load paths (shell load screen, `--load`). Resume is port-designed: the original's
resume was not traced (pins-army §5); loading restores the battle, and its end runs the campaign flow.
Lane B writes the field from `BattleScreen::buildSaveGame()`.

A4. **#176 driver.** `shell/headless_battle.*`: play a loaded battle to its end with both seats AI
(reuse `tests/ai_battle_e2e_test.cpp`'s `pumpAiHalf` loop — move it into the new file and have the test
call it), returning the end result, VP and grade. CLI: `--play-to-end` on `--scenario`, and
`--campaign <stem> --side <n> [--max-battles k]` chaining battles through `campaign_run` with fresh
loads, one line per battle (stem, column, step). Test: chain at least two battles of one short campaign.

### Lane B — battle end and the result screen

Files: `shell/screens/battle_screen*.{h,cpp}`, `shell/screens/report_screen.*`,
`shell/screens/briefing_screen.*`, `shell/screen_manager.cpp` (music), their tests.

B1. **Battle end in a campaign.** pins-screens §2.11 / pins-flow headline 3: with `ctx.campaign` set,
show modal 0x66 string 651 (Yes/No, reuse `ConfirmModal`). Yes opens the Save As panel (reuse
`LoadSaveScreen` save mode, `kSaveAs`), then the result screen; a cancelled or failed save still advances.
No goes straight to the result screen. Record the battle once (`recordBattle`: killed/wounded from
`LossTotals`, VP from `vpAccrued`, the column from `outcomeColumn`). Do not port the possible double
accumulation on re-entry to 0x3d7 (pins-flow open risk).
B2. **Remove the endgame movie** (`endgameSmkName` and its call), all battles; comment the reason.
B3. **Result screen.** pins-screens §2.2 and §3: stage 1 `<outcome>.lbm` without text, stage 2
`<outcome>2.lbm` with the report; music per MUSIC.TXT rows 7–11. Applies to standalone battles too.
In a campaign the second click calls `continueCampaign(ctx, column)`; standalone is unchanged.
B4. **Briefing music** Batcry_F (pins-screens §3, D5). Briefing START is unchanged in PR 1.
B5. **Save wiring.** `buildSaveGame()` copies `ctx.campaign` into the save (lane A's field).

### Lane C — campaign screens and routing

Files: `shell/campaign_flow.*`, `shell/screens/campaign_select_screen.*`, `shell/screens/select_common.*`
(D1 only), `shell/screens/campaign_end_screen.*`, `shell/screens/main_menu_screen.cpp` (clear
`ctx.campaign` on entry), `main.cpp` (factory case), `ui/` font carve if needed, their tests.

C1. **`campaign_flow.cpp`.** Begin (load `.CMP` + `.BTL`, `startCampaign`, `firstBattleStem`, stage);
stage a battle (reuse the standalone load: `loadScenarioSet` + `BattleModel`, `playerSide` = run side,
the other side AI, as `scenario_select_screen` does; then the briefing); continue (route by
`CampaignStep`). Facts: pins-flow §1, headline 9 (side is a free choice; the AI seat as standalone).
C2. **Campaign select START and side choice** (pins-screens §2.1; `004d7fb0`). D1 flag slot (70,22): the
geometry is shared with battle select, so check it against `re/oracle/` battle-select captures before
changing `select_common`. D2 `.MRT` cut (0,0,388,155) at (241,98). D6: START with nothing chosen raises
modal 0x66 (strings 669/683), untitled `NoticeBox`. Fix the phase comments in `campaign_select_screen.h`.
C3. **Battle-choice mode** (pins-screens §2.4): the select screen with one list of the tokens' `.SCF`
full names, START only, strings 702–705, the campaign `.MRT`. The commit stages the picked stem.
Check `0045a550`'s battleNum handling once in the bytes (pins-flow §7 notes a −1 on the choice path)
and tell lane A if the model needs it.
C4. **Campaign end screen** (pins-screens §2.8): the `*3` art, uppercase "<Confederate|Union> <label>"
headline, the Battles Fought summary format and tab stops, music, any click to the main menu and
`ctx.campaign` cleared. Font `[0x5f2904]` (pins-screens §4): carve it if the font tooling makes that
small; otherwise use the nearest carved font and log the carve in the quality ledger.

## Verification

- Unit tests per task; the lane A corpus walk; the lane A driver chaining two battles.
- A menu-flow e2e (lane C, `tests/menu_flow_e2e_test.cpp` pattern): main menu → campaign select →
  side → START → briefing → battle → forced end → 651 No → result (two clicks) → next briefing.
- Mutation checks, scripted, a handful per gate: the column flip, the won/lost rule, the `EC` rules, the
  prefix match bound, the #179 cell, the totals reset, the save version gate.
- Render tests for the new and changed screens (result stages, choice, campaign end, select fixes).

## Order

Seam → lanes A, B, C in parallel → one reviewer per lane (fidelity and quality) → merge A, B, C into
the stage branch → whole-stage fidelity audit → PR. Andy merges.
