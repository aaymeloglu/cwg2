# Shell flow — oracle capture (Stage 4 ground truth)

Boot→menu flow of the original observed live under the Wine oracle
(WineHQ wine-11.0 from the wine-stable cask payload, extracted to
`~/oracle-wine` with quarantine stripped; prefix `~/.wine-cwg2-whq`; the
Stage-0 GPTK build now hard-crashes with an `alloc_pages_vprot` assert and is
retired — see docs/oracle/setup.md addendum). Screenshots live in re/oracle/
(gitignored — original art). This note records *facts a reimplementation
needs*: flow order, per-screen contents, cursor shapes, palette/transition
behavior. Text and layout facts only; no image data.

Capture session: 2026-07-08, Andy driving, coordinator filling rows live.
Oracle data caveat — **RESOLVED (Stage 5, 2026-07-08)**: the empty
battle/campaign lists were a `GamePath` ini misconfiguration
(docs/oracle/empty-lists-fix.md); with the fix applied the lists populate
and the Confederate-flag crash is gone. List-content and battle-screen
ground truth now lives in re/notes/battlefield.md; layout/chrome/cursor/
music/flow observations below were unaffected throughout.

## The observed boot flow

```
launch → intro movie 1 (INTRO1.SMK) → intro movie 2 (INTRO2.SMK)
      → CREDITS screen (multi-page, auto-advancing, click-to-end)
      → MAIN MENU (title art + six buttons)   ← this is the shell hub
```

There is NO separate title screen: the title art (TITLE.LBM) IS the main
menu background. The 0x7e "splash" dialog (ui_TitleSplashDlgProc) was never
visibly observed — if it shows, it is instantaneous/behind the movies.
There is NO Windows menu bar on the game window in any shell screen.

## Capture checklist (one row per observation)

| # | observation | result |
|---|---|---|
| 1 | Intro movie order and skip behavior | INTRO1 then INTRO2; clicking during a playing movie advanced to the credits. Granularity ambiguity: the click may have skipped just the current movie or the whole remaining sequence (movies chain seamlessly; not re-tested against the crashy oracle). Port keeps per-movie skip; re-check at the fidelity pass. |
| 2 | What appears after intro | A multi-page CREDITS screen: full-screen battle paintings with credit text bands top and bottom (e.g. "Creative Director / Chris Beatrice", "Music / Keith Zizza"). ~Half a dozen painting+text pages, each shown a few seconds (matches the RE ~6 s GameIntroClass cadence), click ends the credits early, sequence auto-ends into the main menu. Art: likely the CREDIT*.LBM family in PICS (credit0.lbm was already cited by the ui lane) — implementer to confirm file list. |
| 3 | Main menu | TITLE.LBM burning-city painting with SIX overlay buttons in two rows of three, lower third of the screen: LOAD SAVED GAME · CAMPAIGNS · BATTLES / MULTI PLAYER · EDITOR · QUIT. Buttons are light-gray rectangular plates with dark small-caps labels (drop-shadowed game font). See 03-main-menu.png. |
| 4 | Menu bar contents | NONE — no Windows menu bar is present on any shell screen (the WM_COMMAND menu the RE found presumably belongs to battle/editor phases). |
| 5 | Battle select | Parchment full-screen in-engine panel. Heading "WHICH ARMY WILL YOU COMMAND?"; Confederate battle flag (left) and US flag (right) as clickable army pickers; TWO gold-framed list wells with gold scrollbars: "HISTORICAL BATTLES" and "ALTERNATE BATTLES"; gold instruction panel below ("Welcome, General. …Select a battle…, choose which army…, Press the Options button…, press Start to begin."); a sepia bridge etching bottom-center (battle preview art area); embossed gold buttons OPTIONS and BACK bottom-left, START bottom-right; a dark red-brown STATUS BAR strip across the very bottom ("Select A Historical Battle"). See 04-battle-select.png. |
| 6 | Campaign select | Same parchment layout: single "CAMPAIGNS" gold list well (left); a gold-framed PAINTING on the right (the campaign overview art — the .CMP "portrait"/.MRT image); same instruction panel (campaign wording), same OPTIONS/BACK/START buttons and status bar. See 05-campaign-select.png. |
| 7 | Options screen | A genuine Win32 DIALOG (template 0xbe), opened from the OPTIONS button ON the battle/campaign screens — the main menu has no Options entry. Controls + captured defaults: Difficulty radios (•Beginner / Intermediate / Advanced); Visibility: ☑ Full Visibility, ☐ Line of Sight (greyed), ☑ Line of Fire; Time Limit radios ALL GREYED pre-battle (•none / 5 / 10 / 15 / 20 / 30 min); Music radios (No Music / •Historical / Alternate Renditions / Random Selections); "Show After Combat Report?" radios (•Always / Never / Only When I Attack / Only When I Defend); ☑ Sound Effects, ☑ Video Clips, ☐ Turn Separators (greyed), ☐ Auto-Select Next Unit, ☑ Auto-Resolution Switching; Scrolling Speed and Movement Speed arrow-sliders (Fastest…Slowest, both observed at the Fastest end); single Confirm button (no Cancel). Left column captioned "These Options Must Be Set Prior To Play:", right column "These Options Can Be Changed During Play:". See 06-options.png. |
| 8 | Load screen | In-engine WOOD PANEL over the main-menu art, titled "Load a Game": a name field above a gold-framed list well with scrollbar; embossed buttons Delete · Back · Load. Position matches the decomp blit rect ≈(100,120)–(537,359). See 07-load.png. |
| 9 | Cursor | Game sprite cursor throughout (no OS cursor). Default on menu/battle/campaign screens = HAND. Hovering a main-menu button = SWORD. Hovering OPTIONS/BACK/START on the select screens stays HAND. |
| 10 | Transitions | Hard cuts everywhere (no fades observed). |
| 11 | Palette cycling in shell | None observed. |
| 12 | Music | Intro movies carry their own soundtracks. Then ONE looping music track (different from the movie audio) spans credits + main menu + battle select + campaign select — it does not change per screen. Track filename not identified; pick from the music table (g_MusicDescTable) and ear-check at fidelity. **Addendum (Task 17):** `SPREAD/MUSIC.TXT` (the g_MusicDescTable cue sheet) *contradicts* the one-track observation — screen 0 "Credits/Main Menu" = Batlcry.wav (annotated "start after the intro smack and play through the credits and the main menu"), screen 1 "Battle/Campaign Selection" = Johny.wav. The port follows the cue sheet (Batlcry for credits/menu/load, Johny for the selects); reconcile against the ear at the Task 22 fidelity pass. |
| 13 | Window | Title "Civil War Generals II"; 640×480 content at 1× under wine. Intro movies play at NATIVE size CENTERED in the window (09-credits-3.png: the 400-wide movie box centered); the surround appeared WHITE in the oracle — possibly an unpainted-window artifact of wine rather than intended black; port uses black bars (cosmetic, note for fidelity). |

## Task 16 TODO(shellflow) reconciliation

| # | question | result |
|---|---|---|
| T1 | Intro skip granularity | Ambiguous (see row 1). Keep per-movie; re-check at fidelity. |
| T2 | Intro filenames/order | INTRO1 → INTRO2 confirmed as the flow; both present. |
| T3 | Title advance trigger | OBSOLETE — there is no separate title screen. Flow is intro → credits → main menu. Port change: replace TitleScreen with a CreditsScreen (multi-page, ~6 s/page, click-to-end) and make MainMenu the TITLE.LBM + buttons screen. |
| T4 | Title art identity | TITLE.LBM confirmed (main-menu background matches it exactly). |
| T5 | Title/menu music | One shared track across credits/menu/select screens; file TBD (row 12). |
| T6 | Title palette cycle | No shimmer observed → wantsPaletteCycle stays false. |
| T7 | Credits behavior | Confirmed as its own screen between intro and menu: ≥6 painting pages, text bands top+bottom, few seconds per page (≈6 s RE cadence), click ends early, auto-ends to menu. |

## Port bugs found during the session (in OUR build, ride-along checks)

1. **INTRO2.SMK renders vertically squished** in the port (≈⅓ screen height).
   INTRO2 is stored 400×148; Smacker carries a Y-scale flag (Y-doubled /
   Y-interlaced) that the original honors (≈400×296 display). Our SmkVideo/
   SmkPlayer ignores it. Fix: read libsmacker's y_scale_mode and double the
   presented height when set.
2. **Any keydown skips the movie, including bare modifiers** — the macOS
   screenshot chord (⌘⇧4…) skipped playback. Fix: ignore pure modifier
   keydowns (and likely repeat events) in the skip poll and in menu advance.
3. cwg2tool SMK playback A/V sync: PASS (ear-checked, CA_EG_1R.SMK).
4. Port boot flow eyeball: intro plays with sound, per-movie skip works,
   title art + palette correct, sprite cursor visible, Escape quits. The
   post-title BlankScreen clears to palette index 0 which is orange in
   TITLE.LBM's palette — harmless placeholder behavior.

## Oracle environment note

GPTK wine64 (Stage 0's build) now aborts at launch:
`Assertion failed: (end <= pages_vprot_size << pages_vprot_shift), alloc_pages_vprot, virtual.c:1032`
(32-bit VM reservation failure, both plain and /desktop launches). Working
replacement: WineHQ **wine-11.0** — `brew install --cask --no-binaries
wine-stable` (Homebrew 6 removed `--no-quarantine`; Gatekeeper DELETED the
quarantined app from /Applications after install, so the working recipe is:
extract the cask's cached tar.xz to `~/oracle-wine/` and
`xattr -dr com.apple.quarantine ~/oracle-wine`). Prefix `~/.wine-cwg2-whq`
mirrors the Stage-0 layout (game payload + path-corrected Civilwar.ini).
Launch: `WINEPREFIX=~/.wine-cwg2-whq "$HOME/oracle-wine/Wine
Stable.app/Contents/Resources/wine/bin/wine" Cwg2.exe` from an interactive
terminal. Open issue: battle/campaign lists empty + Confederate-flag crash
(data/path or wine-11 issue) — needs investigation before Stage 5 relies on
the oracle for battle rendering.

## Screenshot index

| file (re/oracle/) | screen |
|---|---|
| 01-intro.png | Intro movie ("an Impressions production" card, native-size centered) |
| 02-credits.png, 08-credits-2.png | Credits screen pages (painting + text bands) |
| 03-main-menu.png | Main menu (TITLE.LBM + six buttons) |
| 04-battle-select.png | Battle select (parchment, two lists, flags) |
| 05-campaign-select.png | Campaign select (parchment, one list + painting) |
| 06-options.png | Options Win32 dialog (from battle/campaign OPTIONS button) |
| 07-load.png | Load a Game wood panel over the menu |
| 09-credits-3.png | Intro movie footage (sepia cavalry, native-size centered) |

## Consequences for the port (Tasks 17–21 rescope)

- **Task 17 (main menu):** MainMenuScreen = TITLE.LBM background + six
  in-engine buttons (two rows of three, lower third): LOAD SAVED GAME →
  LoadSaveShell, CAMPAIGNS → CampaignSelect, BATTLES → ScenarioSelect,
  MULTI PLAYER (disabled), EDITOR (disabled), QUIT → quit. Button plates are
  light gray with dark small-caps labels (approximate with fills or find the
  button art). Sword cursor on button hover, hand elsewhere. The existing
  TitleScreen is REPLACED by a CreditsScreen (intro → credits → menu); the
  GamePhase::Title slot becomes the credits phase (or is renamed).
- **Tasks 18/19 (battle/campaign select):** NOT Win95 dialogs — parchment
  in-engine screens. Background + gold frames almost certainly ship as
  full-screen LBM art (hunt PICS for the parchment/select-screen files);
  the port draws list text, flags highlight, preview art, and status-bar
  text over it. Win95Style does NOT apply here; use the widget toolkit's
  logic (ListBox/Button behavior) with screen-specific drawing, or a
  ParchmentStyle if cleaner. Army-flag picker + START gating and the
  bottom status bar are part of the screens.
- **Task 20 (options):** stays a Win95Style dialog as planned (it IS a real
  Win32 dialog — template 0xbe). Reached from the battle/campaign screens'
  OPTIONS button, NOT from the main menu. Control set + defaults captured in
  row 7; note the pre-battle greyed groups (Time Limit, Line of Sight, Turn
  Separators).
- **Task 21 (load/save):** the wood "Load a Game" panel over the menu art —
  in-engine panel (wood texture likely ships as art; hunt PICS), gold list
  well, Delete/Back/Load buttons.
- **New fix work (pre-Task 17):** SMK Y-scale flag; modifier-key skip;
  CreditsScreen implementation (multi-page ~6 s cadence, click-to-end).
- Music: one menu track across all shell screens (mechanism exists;
  identify the file when wiring Task 17).
