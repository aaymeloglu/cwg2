# Stage 39 pins: the between-battle screens

Labels: **(bytes)** = read this pass from `Cwg2.exe` (`re/export/stage15-evidence/disasm.py`, or raw section
reads; helpers `string_slot.py` / `phase_sites.py` / `va.py` in this directory); **(decomp)** = Ghidra export only;
**(corpus)** = shipped data under `iso/CWG2DATA/`; **(oracle capture)** = `re/oracle/*.png` in the root checkout;
**(inferred)**. String ids come from `string_slot.py` (cache slot → RT_STRING id, bytes) and `rsrc_string.py`.
Flow logic (outcome index, `.BTL` advance, token pick, `004d72d0`, `00430da0`'s campaign part) is pins-flow's.
This file cites it and does not re-pin it.

## 0. Corrections to the brief's phase map

The wndproc router `ui_GenericPanelWndProc` (`0042c660`) and the phase entry sites settle which screen each
phase is (bytes: `phase_sites.py`; decomp for the router's case bodies).

| phase | wndproc | what it is | brief / notes said |
|---|---|---|---|
| `0x3d7` | `0042d020` | the **per-battle result** screen (standalone and campaign alike), two stages, then the campaign advance | "campaign summary" |
| `0x3d8` | `00401000` (named `state_BuildCasualtyReport`) | the **Field Hospital Recovery Report** (`hospital.lbm`). In a campaign it is the next-battle interlude. | "interlude, driver `0042d6a0`" |
| `0x3d9` | `0042d6a0` (`armopart.lbm`) | Armory unit screen. **Unreachable** (§2.10). | `0042d6a0` = interlude driver |
| `0x3da` | `004cb650` `ui_WeaponsWndProc` | weapon purchase (Armory, pins-armory-size) | — |
| `0x3db` | `004015f0` (named `state_ShowAfterActionReport`) | the **campaign end**, which is also the **campaign summary** ("Battles Fought", `00401c40`, `*3.lbm` art) | two screens |
| `0x3dc` | `0042cdd0` | mid-battle casualty report (`gameover.lbm`) | — |
| `0x3e1` | `004d6cb0` (Pc_battl.c) | **battle** select | port: CampaignSelect |
| `0x3e3` | `004d6cb0`, or `ui_ChoiceWndProc` `00459b30` (Pc_choice.c) when `[0x4ed188]`≠0 | **campaign** select, or the **battle-choice** screen | port: "network variant" |
| `0x3e0`/`0x3e2` | `00449030` | the briefing ("Full Description"). `0x3e2` is the pre-battle briefing for battles and campaigns. | port: ScenarioSelect |

Main menu (bytes): the `0x3d6` click switch indexes byte table `0x4dd90c` by `id−0x352` into jump table
`0x4dd8f0`. `0x376` (CAMPAIGNS, rect `(0x102,0x156)`) → `4dd22d` → `push 0x3e3` (`4dd25a`). `0x377` (BATTLES)
→ `4dd26c` → `push 0x3e1` (`4dd299`). Hover ids agree. `0x3e3` registers `0xbc2` "Select a Campaign" (id 611)
on the list. `0x3e1` registers `0xbba` "Select A Historical Battle" (609) and `0xbbb` "Select An Alternate
Battle" (610) (`0043d060`, decomp; strings via `0042a150` slots, bytes). `0045a550` sets `g_IsCampaignGame=0` only when
the phase is `0x3e1` (decomp). Its only caller is the choice screen (`45a546` ← `45a540` ← `459d82`, bytes), so
its `0x3e1` branches are dead. The select screens' START check is `004d72d0` (§2.1).

## 1. The live between-battle chain

Every arrow below is a `push imm32; call state_ChangePhase` site (bytes, `phase_sites.py`) unless marked.

```
battle ends (END TURN path) ─ 004c0750 ─ 004c0800 (flow) ─ campaign: modal 0x66 id 651 (§2.11)
          ─ push 0x3d7 @4c0895, or after the Save-As save, push 0x3d7 @4d20c7
   [00458d30 → video_PlayEndgameSmk → push 0x3d7 @458ea6 is the 004c4050 path, off the .CMP flow per pins-flow]
0x3d7 result 0042d020
  WM_CREATE: <outcome>.lbm, music, cursor          click 1: <outcome>2.lbm + 004306e0 report text
  click 2: standalone → g_GameType=-1, 0x3d6 main menu (decomp)
           campaign  → .BTL advance (flow); optional dialog 0x66 (§2.3); token pick (flow)
                       "EC"/"LC"/"WC" (0x4f0ed4/d8/dc, bytes) → push 0x3db @42d62e
                       >1 token → [0x4ed188]=1, clear framebuffer + present, push 0x3e3 @42d5eb
                       else → 004adf70 + 004ab480 (writes the hospital text) → push 0x3d8 @42d613
0x3e3 choice ui_ChoiceWndProc  START → 0045a550 → g_NextBattleName = picked stem
                                  → 004adf70 + 004ab480 → push 0x3d8 @45a6fd
0x3d8 hospital 00401000  done (cmd 3, [0x4fe538]==0) → 004aab80 → push 0x3da @401239
0x3da weapons 004cb650   done → "Is your weapon purchase complete?" (id 399) → loader_ReloadRosterDatabase(
                         &g_NextBattleName) 004aa7d0 → push 0x3e2 @4aab5f
0x3e2 briefing 00449030  START (cmd 3, phase≠0x3e0) → command 7 → 0044d9b0 case 7 → 00449a10 → 00449ba0
                         → push 0x3a0 @449c48; .NSC reload 004057a0 (campaign battle > 0) (decomp)
0x3db campaign end 004015f0  any click off the scroll arrows, or done → g_GameType=-1, 0x3d6 main menu (decomp)
```

The first battle takes the same route without the result screens:

- Campaign select START (single player) submits a command.
- `0044d9b0` case 6 → `004d7f90` → `004d72d0` (flow). This is from the callgraph; the packet type is
  inferred.
- `004d72d0` pushes `0x3e2` at `4d761f` (bytes) in both modes; pins-sweep §2.3 agrees.
- The briefing → `00449ba0` → `loader_ReadNscScenario` (`g_CampaignBattleNum==0`) (decomp).

`game_phase.h`'s START path (`004589c0` → `004dde50` → `004ddc30` → `0x3e0`) is reached only from `00458630`
and `00458860` (callgraph), the net path, not single-player START.

## 2. Screens

### 2.1 Campaign select (`0x3e3`, Pc_battl.c) and the side choice

- **Art** (decomp `004d76a0`): `backdrp5.lbm` is the full-screen backdrop and `startj.lbm` the chrome atlas, the
  same as battle select. The `.MRT` painting is §2.9.
- **Side state** (decomp): WM_CREATE sets `g_CampaignSideFlag = 2` (none chosen). A flag click goes through
  the command queue to `004d7fb0(side)`. That sets the chosen flag widget to state 2 and the other to 0, and
  writes `g_CampaignSideFlag = side` (0 = Confederate, 1 = Union) at once. Pins-flow owns what START does
  with it (`004d72d0`).
- **Flag geometry** (bytes: hover rects in `0043d060` `0x3e3` arm; the Pc_choice paint uses the same points):
  - Confederate slot `(0x46,0x16)` = (70,22), 82×64. Hover id 3000 → id 607 "Command the Confederate Army".
  - Union slot `(0x1d9,0x14)` = (473,20), 84×72. Hover id `0xbb9` → id 608 "Command the Union Army".
  - Capture 05 puts the Confederate flag's left edge at about x=70 (oracle capture, measured). The port blits
    it at **(28,23)**, the atlas source rect used as the destination. Issue draft D1.
- **Flag polarity** (bytes: the `0x4f3b98` sprite table read by `ui_ChoiceWndProc`'s paint, `00459b30`):
  - STARTJ holds three cuts per flag. Confederate: (28,23) faded, (114,23) half, (201,23) full. Union:
    (291,20) faded, (381,19) half, (473,20) full.
  - The choice screen draws the player's side full and the other side faded: side 0 uses sprites 4+6, side 1
    uses 2+8.
  - Capture 05 (nothing chosen) shows both flags faded (oracle capture). The port's polarity is right.
    Its comment that the at-rest capture shows both flags saturated is wrong.
- **Strings** (bytes):
  - heading "Which Army Will You Command?" (417), font `[0x5f4e88]`
  - list header "Campaigns" (618, slot `[0x5e11b8]`)
  - welcome text: id 685
  - START hover: 616 "Confirm Selections and Begin Play"
  - OPTIONS 613, BACK 614
- **START gating** (bytes, `004d72d0`): START with no flag or no campaign raises
  `00483e50(0x66, 0, 0, "", …)` with id 669 or 683 "General, you must select a Flag and a Campaign before
  Starting…" (pushes at `4d7314`, `4d733b`, `4d737c`, `4d73a3`). Which condition picks which id is pins-flow's.
  The port shows a status-line hint instead of the modal (D6).
- **Music** (bytes, `0043cce0`): id 1, MUSIC.TXT screen 1 `Johny.wav`.
- **Port reuse**: `campaign_select_screen.cpp` as is, plus the D1 flag fix, the D2 painting origin, and the
  phase comment.

### 2.2 Per-battle result (`0x3d7`, `0042d020`), the screen every campaign battle ends on

Decomp for the body; strings and constants are bytes.

- **WM_CREATE**: `[0x5023a0] = campaign_ComputeBattleOutcome()` (pins-flow / pins-vp.md). The art name
  depends on the outcome and `g_CampaignSideFlag` (the human's side):

  | outcome | side 0 (Conf) | side 1 (Union) | cursor `[0x583b40]` | music id (MUSIC.TXT) |
  |---|---|---|---|---|
  | 3 | `draw.lbm` | `draw.lbm` | `0x27` | 11 `Johnysad.wav` |
  | <3 | `rebwin.lbm` | `unondef.lbm` | `0x19` / `0x1f` | 8 `Dixie.wav` / 9 `Johnysad.wav` |
  | >3 | `rebdef.lbm` | `unonwin.lbm` | `0x17` / `0x21` | 10 `Johnysad.wav` / 7 `Batlhymn.wav` |

  The music test is `<3` for side 0 and `<4` for side 1. Outcome 3 is handled first, so the two agree.
  `[0x583b40]` is the screen cursor id read by `input_CursorIdForUiMode` `0044e6c0`.
- **Stage 1** paints only the art, with no text.
- **Click 1** (`0x201`, anywhere): `00474f20` splits the name, `"2.lbm"` (`0x4f0ee0`) is appended, and the image is
  re-decoded. For example `rebdef.lbm` becomes `REBDEF2.LBM`, a faded copy of the same painting (corpus,
  decoded). WM_PAINT then calls `004306e0` for the report text (pins-vp.md §4.3).
  - Capture 60 is exactly this stage: faded art plus the report (oracle capture).
  - That closes state.md's "which suffix" dead end: stage 1 is no suffix, stage 2 is suffix `2`, and the
    campaign end is suffix `3`.
- **Click 2**: the advance in §1.
- **Click areas** (`0043d060` `0x3d7`): done `0x367` at `(0x24e,0x1b7)-(0x271,0x1c9)`, hover `0x804` "Exit this
  screen and continue" (127). The wndproc ignores the rect: any left click advances.
- **Port reuse**: `report_screen.cpp` (`kEndgame`) is the screen. It draws the report on the no-suffix art
  for both clicks and has no music (issue draft D3).

### 2.3 End-battle text dialog `0x66`

- **Call**: `0042d020` calls `FUN_00483e50(0x66, 0, 0, "", text)`. The caption is `[0x4ed22c]` = `""` (bytes).
  The text comes from `campaign_ReadEndBattleText` `004aa330` (flow).
- **Look**: the generic wood message modal, an untitled body and OK. The port's `NoticeBox` with no
  `setTitle` is the same thing (inferred from the shared `00483e50` path the port already models).
- **The same modal** is the select screens' START refusal (§2.1, bytes) and the choice screen's (§2.4). Its
  look can be captured with one click.
- **End-text reachability**: **no shipped `.BTL` cell carries a text id other than 99999** (corpus: every value column
  of all 17 `.BTL`s). `63_TENN.TXT` holds ids 1001/1002, but nothing references them. The other 16 `.TXT`
  files are 0 bytes. The end-text use is unreachable with shipped data.
- **Port**: reuse `NoticeBox`. Low priority.

### 2.4 Battle-choice screen (`0x3e3` with `[0x4ed188]=1`, `ui_ChoiceWndProc` `00459b30`)

Entered from `0042d020` when the pick leaves more than one token. The entry blacks the framebuffer and
presents it before the phase change (decomp). It is a cut-down clone of the select screen (Pc_choice.c).

- **Art** (decomp `00459dc0`): the same `backdrp5.lbm` and `startj.lbm`, and the same chrome cuts (bytes,
  table `0x4f3b40`):
  - one list well at (10,101) 228×152
  - instruction panel at (104,267) 432×79
  - no second well, no OPTIONS or BACK plate
- **Widgets** (bytes, tables):
  - START plate at (544,403) 86×27, command 4 (`0x4f3d68`)
  - list box at (21,129) 184×110, commands 10/11 (`0x4f3df8`)
  - a load-multiplayer plate at (544,371), cmd 3, only when `004d6ba0` (net) is true (`0x4f3d90`)
- **Text** (bytes):
  - heading "Please Choose Your Next Battle" (702), font `[0x5f4e88]`, rect (239,30)-(401,98)
  - list header "Battles" (703), font `[0x5f44e0]`, rect (13,108)-(234,126)
  - description panel (107,270)-(530,341) inset 4, font `[0x5e0618]`. It shows the highlighted battle's `.SCF`
    description (record `+0x46`), else 704 "You must choose which battle to fight next.\nSelect your choice
    from the list."
- **Hover**: list `0xbc3` "Select a Battle" (705), START `0xbc0` (616). No flag hovers are registered in this
  mode (`0043d060`).
- **Flags** (bytes): static, showing the campaign side (§2.1 polarity). They cannot be clicked: there is no
  command for them.
- **Painting** (decomp `0045a3d0`): the campaign's own `.MRT` at (241,98). `00459f20` re-reads the `.CMP`
  (`<btl stem>` + `".cmp"` `0x4ed9d4`).
- **List** (decomp `00459f20`): one `<token>.scf` (`0x4ed224`) per token of `g_NextBattleName`, each read with
  `00471c30`. The list is sorted with comparator `0045a210`. `alt_indices` is allocated but never filled, a
  vestige of the select screen.
- **START** (decomp `0045a550`): with nothing highlighted, dialog `0x66` id 669 "Sir, you must choose a Flag
  and a Scenario before starting…". Otherwise the stem of the pick goes to `g_NextBattleName`, then
  `004adf70` and `004ab480`, then `0x3d8`.
- **Music**: id 1 `Johny.wav` (bytes).
- **Port reuse**: `CampaignSelectScreen` in a "choice" mode: no OPTIONS, BACK or flag clicks, fixed flags,
  heading 702, header 703, the `.SCF` description, and the list from tokens. `select_common`'s parchment
  helpers and `ParchmentListSkin` carry over. Small new code; no new screen class needed.

### 2.5 Field Hospital Recovery Report (`0x3d8`, `00401000`), the campaign interlude

- **Art**: `hospital.lbm` (bytes, string `0x4eb258`). The painting has "Field Hospital Recovery Report" baked
  at its top, and a wood band plus a green key at the bottom (corpus, decoded).
- **Widgets** (bytes, tables `0x4eb1f8`/`0x4eb1d0`; atlas cuts `0x4eb0b8` from surface `[0x5f3dc4]`):
  - up arrow (22,78) 27×35, cmd 1
  - down arrow (22,386) 27×35, cmd 2
  - done (590,439) 42×19, cmd 3
  - click areas `0x365`/`0x366`/`0x367` at the same places
  - hovers `0x803` "Get previous page of information" (126), `0x802` "Get next page of information" (125),
    `0x804` (127)
  - cursor 6 on the buttons, 5 elsewhere (`0043d060`)
- **Text**:
  - `004013b0` reads `<campaign stem><g_CampaignSideFlag>.txt` from the campaign directory
    (`loader_BuildDataPath(…,3)`). A missing file gives an empty panel.
  - The text is word-wrapped (`004d63b0`) and painted by `004d5ee0` into (71,45)-(622,429), font
    `[0x5f4128]` (16×14 cells), left-aligned, with a line scroll offset.
  - A tab advances the pen to the previous tab anchor + `0xb4` (180) px (bytes, `004d5ee0`).
- **Who writes the text**: `004ab480` (database.c, decomp). It opens both sides' files `"wt"` and writes them
  from the leader and org delta tables. This is state.md's "writer not located" `%s%d.txt`.
  - Its content logic has **no owner** in the README.
  - pins-armory-size notes only that it allocates `DAT_00516f40`. `004adf70`, which runs before it, is
    unowned too.
  Its template strings (bytes):
  - 620 "Name\tHealth\tCondition\n\n"
  - 629 "Promotions\n"
  - 699 "Name\tUnit\tPromoted To\n\n"
  - 700 "\n\n\tReplacements\n\n"
  - 630 promotion for valour; 632 recovered, returns to duty
  - 633 temporary command; 634 mortal wound
  - 635 promoted; 636 died in hospital
  - 637 amputation, retired; 638 hospitalized
  - 639 temporary leader; 640 transfer and rename
  - 648 "His unit is now led by %s %s."; 701 "the "
- **Done**:
  - In the interlude (`[0x4fe538]==0`): `004aab80`, then `0x3da` weapons.
  - Opened from the battle menu "Hospital Report" `0x9cd9` (campaign only, `push 0x3d8 @4d2399`, sets
    `[0x4fe538]=1`): `audio_StopSpeech` and close (`004ddd40`), back to the battle.
- **Music**: id 12, `Grace.wav` (bytes `0043cce0` case `0x3d8`; corpus MUSIC.TXT).
- **Speech**: none. The `camp1`/`camp2`/`eog` event WAVs are dead and absent (av.md, Stage 7 Task 10).
- **Port reuse**: `ReportScreen`'s backdrop, wood-band and `done` code. The scrolling text panel is new.
  `report_screen` has no scroll. Pull a `ScrollTextPanel` out for §2.5 and §2.8 to share. It also needs a
  `[0x5f4128]` font carve (§4).

### 2.6 Weapons purchase (`0x3da`), pointer only

Pins-armory-size owns it. Its exit in the interlude is in §1.

### 2.7 The next battle's briefing (`0x3e2`, `00449030`)

- **Entry**: `loader_ReloadRosterDatabase` reads the next battle's `.SCF` metadata into `[0x4f6178]`, sets
  `[0x5811b8]=0`, and pushes `0x3e2` (bytes for the push; decomp for the rest).
- **The screen** is the standalone briefing: description scroll `0xc1c`/`0xc1d` (641/642), the commander
  portraits `0xc1e`/`0xc1f` (643/644), map `0xc20` (645), and START `0xc21` "Start the Battle" (647). `0xc22`
  "Continue the Battle" (646) is registered first at the same rect (`0043d060`).
- **Music**: id 2, `Batcry_F.wav` (MUSIC.TXT "Full Description").
- **What differs from `0x3e0`** (decomp `004493b0`; bytes for the tables): both phases use the same backdrop
  `full_a.lbm` and the same painters. These show the `.SCF` record `[0x4f6178 + 0x8ec·[0x5811b8]]`:
  - description `+0x46`, font `[0x5f4e64]`
  - title `+0x14`, nameplate font
  - commander portraits `+0x8e4`/`+0x8e8`
  - leader names `+0x894`/`+0x8bc`
  Only the button sprite table differs, six cuts from surface `[0x5f3dc4]`:
  - `0x3e2` (`0x4f2500`): the arrows plus a 42×19 start cut at (76,240)/(76,260)
  - `0x3e0` (`0x4f2578`): the arrows plus a 35×17 cut at (222,352)/(257,352)
  In a campaign the player sees the next battle's standalone briefing with the pre-battle START plate.
  Nothing on it is campaign-specific.
- **START**: on `0x3e2`, cmd 3 submits command 7 → `00449a10` → `00449ba0` (§1). `0x3e0`'s START is the
  in-battle return or the net/`004ddca0` path.
- **Port reuse**: `BriefingScreen` as is, fed the next battle's `ScenarioInfo`. Its START must load through
  the campaign path (`00449ba0` → `004057a0`, pins-sweep §2.3) instead of a fresh standalone load. Check that
  the port draws the 42×19 `0x3e2` start cut (capture 11 is the standalone briefing, also `0x3e2`).

### 2.8 Campaign end = campaign summary (`0x3db`, `004015f0` → `004019b0` → `00401c40`)

- **Grade** (bytes: doubles `0x4ea000..18` = 1.5, 2.5, 3.5, 4.5; decomp for the structure):
  - The grade is the mean of per-battle outcomes `[0x7d235c + 4i]`, i < `[0x7d0fd0]`. Pins-flow owns the
    writer (`00430da0`).
  - Mapping: m ≤ 1.5 → 1, ≤ 2.5 → 2, < 3.5 → 3, < 4.5 → 4, else 5.
  - It is stored into `g_BattleOutcome`.
- **Art, music, cursor**, by grade and side, as in §2.2 but with the `3` suffix: `rebwin3`, `unondef3`,
  `rebdef3`, `unonwin3`, `draw3` (bytes, strings `0x4eb448..80`). Music ids 7–11 and cursor ids are the same as
  §2.2.
  - The `*3` art bakes "THE CAMPAIGN HAS ENDED IN A" (plus "DRAW" on `draw3`) (corpus, decoded).
- **Headline** (decomp, bytes for the constants): when the grade ≠ 3, the screen paints uppercase
  `"%s %s"` (`0x4eb440`) of the side name and outcome label.
  - Side name: "Confederate" (720) or "Union" (719).
  - Outcome label: `00430fc0(grade)`, from the player's view, one of "Major Victory" (240), "Minor Victory"
    (238), "Draw" (236), "Minor Defeat" (677), "Major Defeat" (678).
  - Drawn at x = `0xc6` (side 0) or `0xdf` (side 1), y = `0x5b`, font `[0x5f2904]`, preserve-ink
    (`004d5760`), e.g. "CONFEDERATE MAJOR VICTORY".
- **Summary text** (bytes, format strings `0x4eb48c..550`):
  - Built by `00401c40` into a 300000-byte buffer.
  - Word-wrapped and painted by `004d6130` into (83,100)-(527,454) (`0x4eb430`), font `[0x5f2904]`.
  - Tab stops are cumulative +`0x81`, +`0x7d`, +`0x39` from the line start (bytes, `004d6130`).
  - `\t` is TAB and `\n` newline. "uc" below means uppercased by `00474fe0`.

  ```
  "\n\n"
  uc("Battles Fought\t\tVictory Level\n\n")
  per battle i: uc("<name [0x7d0fd4+0x32*i]>\t\t<00430fc0(outcome i)>\n")
  "\n\n"
  "CONFEDERATE LOSSES\t\tUNION LOSSES\n\n"
  "Killed\tWounded\tKilled\tWounded\n\n"
  "%d\t%d\t%d\t%d\n\n\n"   ← [0x4ed170] [0x4ed178] [0x4ed174] [0x4ed17c]  (C killed, C wounded, U killed, U wounded)
  "Confederate Victory Points\t\tUnion Victory Points\n\n"
  "%d\t\t%d\n"             ← [0x4ed180] [0x4ed184]
  ```

  The campaign-cumulative globals are pins-flow's / pins-army's.
- **Widgets** (bytes, table `0x4eb3e0`): scroll arrows at (22,78) and (22,386), 27×35, cmds 1/2. Paging uses the
  `[0x5f4128]` line height (14) and the painter uses `[0x5f2904]` (also 14), so it is harmless.
- **Exit** (decomp): any left click that `004015a0` does not place on an arrow → `g_GameType=-1`, `0x3d6`
  main menu. Command 3 (done) does the same with a click sample.
  - Quirk: `004015a0`'s bottom bound compares `y+h` with the mouse **x**. Clicks in the column under the up
    arrow do not exit. Harmless; port faithfully or ignore.
- **Cursor**: `0043d060` registers only cursor 7, full screen. No click or hover areas.
- **Video**: none here. `video_PlayEndgameSmk` is called only from `00458d30` (callgraph), which pins-flow
  places off the normal END TURN path (`004c0800` pushes `0x3d7` itself). The clips may therefore never play
  in normal play. That contradicts av.md's "unconditionally at every battle end" and is pins-flow's to
  settle. The clips are absent from the corpus anyway.
- **Port reuse**: `ReportScreen`'s backdrop and art loading plus the shared scroll panel (§2.5). The headline
  and summary builder are new. Small.

### 2.9 The campaign overview `.MRT` painting

- **Placement** (decomp `004d7ba0`; bytes for table `0x4ff470`): cut (0,0,388,155) from the `.MRT`, blitted at
  `(0xf1,0x62)` = (241,98).
  - Campaign select draws `default.mrt` with nothing selected, else the selection's `portrait=` (`.CMP`
    record `+0x30`). `loadsave.mrt` is drawn when called with a non-zero argument (the load screen).
  - The choice screen draws the running campaign's own `.MRT` at the same point (§2.4).
- **Corpus**: `DEFAULT.MRT`'s non-key bounding box is exactly (0..387, 0..154). Its gold frame is at about
  (71,3).
- **Oracle capture**: capture 05's frame is at about (314,104), which puts the origin at about (243,101),
  matching the bytes.
- **Port**: blits at (254,100), about 12 px right of the original. Issue draft D2.

### 2.10 `0x3d9` (Armory units, `0042d6a0`) is unreachable

- No `push`/`mov` of imm32 `0x3d9` exists in `.text`: the only hits are `cmp [0x5f3dc0],0x3d9` and a jmp
  displacement at `4a811e`. No dword `0x3d9` exists in `.data` or `.rdata` (bytes, whole-section scans).
- `0042d6a0`'s only caller is the router (`42c736`).
- `campaign_RunNextBattleInterlude` `00459790` is called only from `0042d6a0` (`42da1d`).
- `armopart.lbm` is absent from `iso/` and `gamefiles/` (corpus).
- All seven `cmp` sites read `81 3d c0 3d 5f 00` (bytes; `phase_imm_scan.py 3d9` in this directory).
  pins-armory-size reached the same verdict independently.
- So the `00459790` → `0x3e0` → `0042c4a0` (`.scn`) next-battle path in `campaign.md` is dead. The live path is
  §1, and pins-sweep §2.3 agrees on `00449ba0`/`004057a0`. Pins-flow and team-lead have been told.

### 2.11 Battle-end save prompt (modal `0x66`, string 651), the first thing a campaign battle shows

- **The call** (bytes `4c0849..4c086e`): `004c0800` sets `[0x4ed168]=1`, clears AI autoplay, and calls
  `00483e50(0x66, 3, 4, "", id 651)`. Only `g_IsCampaignGame` games get it.
  - Id 651 reads "The smoke has cleared, General.\nDo you wish to save the game\nbefore proceeding to the
    campaign screens\nand re-equipping your army?"
  - Mode 4 is the Yes/No pair; 6 = Yes. The caption is empty.
- **Yes** (decomp, bytes for the push): `SendMessage(WM_COMMAND 0x9ccf)`, File → Save As.
  - It checks `004869b0` and `save_CanSaveNow`, then opens the save-name panel `004d4f90` (→
    `ui_LoadSaveCreate` `004d51d0`, the LoadSaveClass wood panel) and writes the INI save-set
    (`save_WriteGameIniSet`).
  - Then, with `[0x4ed168]` set, it pushes `0x3d7` (`4d20c7`). The push sits outside both the
    `save_CanSaveNow` and the name-panel branches. A refused save or a cancel in the panel still advances
    (decomp brace nesting).
  - Only `004869b0` returning 0 skips the push. It returns 0 only when `g_AiAutoPlay == 1`, and `004c0800`
    has just cleared that, so the push is always reached. No soft-lock.
- **No**: `push 0x3d7 @4c0895`.
- **Port reuse**: `ConfirmModal`, the yes/no `00483e50` modal the port already models for File → New. Its
  Yes opens the existing `LoadSaveScreen` in save mode (the Save As route `kSaveAs = 0x9ccf` already exists
  in `menu_bar.h`), then continues to `0x3d7`.

## 3. Music per screen (`0043cce0` cases, bytes; MUSIC.TXT, corpus)

| phase | music id | file |
|---|---|---|
| `0x3e1`/`0x3e3` select, choice | 1 | `Johny.wav` |
| `0x3e0`/`0x3e2` briefing | 2 | `Batcry_F.wav` |
| `0x3d7`, `0x3db` | none in `0043cce0` (they share the skip with `0x3e4`). WM_CREATE plays 7–11 by grade. | `Batlhymn` / `Dixie` / `Johnysad`×3 |
| `0x3d8` hospital | 12 | `Grace.wav` |
| `0x3d9`/`0x3da` | 13 | 4-tune cycle `Intmusic`/`Batlcry`/`Johny`/`Intmusic` |
| `0x3dc` casualty | 6 | `Taps.wav` |

These pin the filenames `report_screen.cpp` lists as an unpinned T15 deferral.

## 4. Fonts these screens use that the port has not carved (bytes, `render_LoadFonts` `0049fa20`)

| global | sheet, rows | cell | used by |
|---|---|---|---|
| `[0x5f4128]` | main, y `0x41..0x5d`, w `0xe0` | 16×14, adv 14 | hospital text (§2.5). Possibly the report's large lines (capture 45), unverified. |
| `[0x5f2904]` | alt (`font5.lbm`), y `0x18e..0x1aa`, w `0xe0` | 16×14, adv 14 | campaign-end headline and summary (§2.8) |
| `[0x5f4e88]` | alt, y `0xc4..0xe6`, w `0x154` | 17×17 | select and choice heading |
| `[0x5f44e0]` | alt, y `0..0x1e`, w `0x96` | 15×15 | list header ("Campaigns" / "Battles") |

The port's select screens draw their headings in `kMenuFontSpec`, a known Task-22 nit. The choice screen can
copy them. Only §2.5 and §2.8 need new carves to be right.

## 5. Port map

| screen | verdict |
|---|---|
| campaign select `0x3e3` | **reuse** `CampaignSelectScreen`. Fix the flag slot (D1) and the painting origin (D2); correct the phase comments. |
| battle-end save prompt (651) | **reuse** `ConfirmModal`, then `LoadSaveScreen` in save mode |
| per-battle result `0x3d7` | **reuse** `ReportScreen` (`kEndgame`). Add the campaign advance as its dismiss callback. Two-stage art and music are D3. |
| dialog `0x66` | **reuse** `NoticeBox`, untitled. The START refusal reaches it; the end-text use cannot with shipped data. |
| battle choice `0x3e3`+flag | **reuse** `CampaignSelectScreen` in a choice mode (§2.4). Small new code. |
| hospital report `0x3d8` | **new screen**, built from `ReportScreen`'s backdrop, wood band and done. New shared scroll-text panel, new font `[0x5f4128]`. |
| next briefing `0x3e2` | **reuse** `BriefingScreen`. START routes to the campaign load (flow). |
| campaign end / summary `0x3db` | **new screen**, sharing the scroll panel with `0x3d8`. New headline and builder, new font `[0x5f2904]`. |
| weapons `0x3da` | pins-armory-size |
| `0x3d9` Armory units | **do not port** (unreachable) |

### 5.1 Scope notes for the PR split

- **Weapons purchase (`0x3da`) is on the only path from one campaign battle to the next.** It sits between
  the hospital report and the briefing (§1).
  - Its exit (`004aa7d0`, which pushes `0x3e2`) carries the roster reload.
  - A skeleton PR needs at least a pass-through `0x3da`, or a stand-in that runs `004aa7d0`'s reload, to get
    from one battle to the next.
- **Live-path functions no pins file owns**:
  - `004adf70`, the org/leader fix-up before the report
  - `004ab480`'s content logic, the hospital-report writer and delta tables
  - `004aab80` has only a size note in pins-armory-size
  - `004aa7d0` and `00449ba0`/`004057a0` are covered by pins-army §2.2 and pins-sweep §2.3

## 6. What the bytes settle, and what needs a capture

The bytes settle:

- all art names, rects, widget positions, strings, music, cursor ids, fonts, and tab stops above
- the two-stage result art, which capture 60 corroborates
- the flag positions and polarity, which capture 05 corroborates

The oracle has never finished a campaign battle, so these are not seen:

1. **`0x3d8` hospital report**: layout of the `%s%d.txt` content.
   - The tab columns are byte-pinned. Whether the table reads well, and the real text for an actual roster,
     are not seen.
   - The writer's content logic (pins-army) is the bigger risk. A capture is the cheapest check of it.
2. **`0x3db` campaign end**: headline placement over the baked "THE CAMPAIGN HAS ENDED IN A", and the
   summary's column look.
3. **`0x3e3` choice screen**: the whole look is byte-derived and has never been seen.
4. **`0x3d7` in a campaign**: same as standalone, with no new look. The capture confirms the advance order.
5. **Dialog `0x66`**: the look is one click away (§7). The end-text content cannot be reached with shipped
   data.

## 7. Oracle capture asks (one batch)

**Session A: the Bull Run campaign (2 battles).** Add A0: the 651 save prompt at the end of each battle.
Answer Yes once (capture the save panel) and No once. It reaches every screen except the choice screen.

- `BULLRUN.BTL` (corpus): BlackH → Bull1..5 → EC.
- BlackH runs ftime 6 to ltime 26, about 21 turns. Bull1 runs 8 to 26. Ending each by END TURN to the turn
  limit is the shortest route.

Captures, in order:

- A1: `0x3d7` stage 1 and stage 2 after BlackH.
- A2: the `0x3d8` hospital report: first page, plus one scrolled page if the arrows are live.
- A3: the weapons screen on entry (for pins-armory-size).
- A4: the `0x3e2` briefing for the Bull battle.
- A5: the battle-menu "Hospital Report" (Ctrl-H) mid Bull battle.
- A6: `0x3d7` after the Bull battle.
- A7: the `0x3db` campaign end, plus one scroll.
- (Unscheduled: Andy declined the oracle session. Note `camp*.sav` is never written on the `.CMP` path — pins-flow §4.) Save the two `BULLRUN0.TXT`/`BULLRUN1.TXT` files the original writes into
  the campaign directory. The `.TXT` pair is executable evidence for the `004ab480` writer.

**Session B: the choice screen.**

- Pins-flow should name the shortest route once its token-pick rule (`004aa150`) is pinned.
- Candidates in the corpus: `WILDERN.BTL` battle 1 (Wilder2H → "EC LWash1" on a Confederate victory) and the
  two-alternative cells in `62_EAST.BTL` ("Cross1 HarpFic1").
- If no one-battle route exists, a one-cell edit of a copied `.BTL` (two stems in BlackH's row) reaches it
  after one battle.

**Dialog `0x66`'s look (no edit needed).** On campaign select, press START with nothing chosen and capture the
modal (id 683). Do it during Session A's setup. The end-text content needs a `.BTL` edit and is not worth
capturing; the text is plain `.TXT` rows.

## 8. Out-of-scope issue drafts

- **D1. The select screens draw the Confederate flag at (28,23), not (70,22).**
  - `campaign_select_screen.cpp` and `scenario_select_screen.cpp` use the STARTJ source rect as the screen
    slot.
  - Bytes (`0043d060` hover 3000 at `(0x46,0x16)-(0x98,0x56)`; the Pc_choice paint at `(0x46,0x16)`) and
    capture 05 put it at x≈70. The click hit-test moves with it.
- **D2. The campaign `.MRT` painting is drawn about 12 px right of the original.**
  - `004d7ba0` blits the (0,0,388,155) cut at (241,98). Capture 05's frame gives about (243,101).
  - The port's capture-fitted origin is (254,100).
- **D3. The endgame report shows one art for both clicks, and no music.**
  - `0042d020` shows `<outcome>.lbm` (no text) and then `<outcome>2.lbm` with the report. Capture 60 is the
    faded `2` art.
  - Music ids 7–11 resolve through MUSIC.TXT to `Batlhymn`/`Dixie`/`Johnysad`. The casualty report (`0x3dc`)
    is id 6, `Taps`.
- **D4. The mid-battle casualty report uses `HOSPITAL.LBM`; the original uses `gameover.lbm`.**
  - `0x3dc`'s wndproc `0042cdd0` loads `gameover.lbm`, and capture 45 matches GAMEOVER.LBM (decoded).
  - `hospital.lbm` is the `0x3d8` Field Hospital Recovery Report.
- **D5. Port phase comments name the wrong phases.**
  - `game_phase.h` says ScenarioSelect = `0x3e0`/`0x3e2` and CampaignSelect = `0x3e1`/`0x3e3`.
  - `campaign_select_screen.h` says `0x3e1`, with `0x3e3` as the network variant.
  - The bytes give battle select `0x3e1`, campaign select `0x3e3` (choice when `[0x4ed188]`), and the
    briefing `0x3e0`/`0x3e2`.
  - Not only comments: `0043cce0` plays music id 2 `Batcry_F.wav` on entering `0x3e2`, the briefing for
    standalone battles too. The port's `phaseMusic(Briefing)` keeps `JOHNY.WAV`.
- **D6. Select-screen START with nothing chosen shows a status-line hint; the original raises modal `0x66`.**
  - `004d72d0` calls `00483e50(0x66, 0, 0, "", id 669/683)` (bytes, `4d7314..4d73a9`).
  - The same likely holds for battle select (669). The port's `NoticeBox` is the reuse.
