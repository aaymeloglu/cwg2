# Wine reference oracle — setup notes (Task 7)

Status: **DONE_WITH_CONCERNS** — the 32-bit game binary loads and runs under
Wine (no crash, no missing-DLL errors, process reaches an idle message-loop
state), but no game window could be confirmed on screen in this environment,
so reaching the main menu is **not verified**. This is documented as a timeboxed,
partial result per the task's instructions.

## Environment

- Host: Apple Silicon Mac, macOS 26.5.1 (build 25F80), arm64.
- Homebrew 6.0.6.

## Step 1 — installing a 32-bit-capable Wine

The task's documented candidates, in preference order, were tried against the
`gcenx/wine` tap and Homebrew core/cask:

| Candidate | Result |
|---|---|
| `gcenx/wine/wine-crossover` | **Not available.** The cask was deleted from the `gcenx/wine` tap (commit `f201026 Delete Casks/wine-crossover.rb`); the tap now ships only `game-porting-toolkit`. |
| `wine-stable` (Homebrew cask, WineHQ) | Cask exists (`11.0_1`), but it depends on the `gstreamer-runtime` cask, which installs via a `sudo installer` pkg. That requires an interactive password prompt, which is not available to this non-interactive session (`sudo: a terminal is required to read the password`). Install aborted; **not usable in this environment** (would likely need a human to run it interactively once). |
| `kegworks` | **Not available** under that name in any tapped repo (`brew search kegworks` returns no cask). |
| `gcenx/wine/wineskin` | **Not available.** Also removed from the `gcenx/wine` tap history (`Delete Casks/wineskin.rb`, `wineskin-devel.rb`). |

Two extra options were tried opportunistically, since none of the documented ones worked:

- **`whisky` (2.3.5)** — installed successfully via
  `brew install --cask whisky` (deprecated/disabled upstream as of
  2026-04-09, but Homebrew still installs it with a warning). Whisky needs to
  download its own patched Wine engine ("WhiskyWine") on first run from
  `https://data.getwhisky.app/...`. That endpoint now returns a Cloudflare
  404 — **the project's CDN is dead**, so Whisky cannot actually run
  anything. `whisky create`/`whisky run` succeed at the CLI level but never
  materialize a `drive_c` because the engine never downloads. Dead end.
- **`gcenx/wine/game-porting-toolkit` (3.0-2)** — installed successfully
  (`brew trust --cask gcenx/wine/game-porting-toolkit` was required first,
  since the tap isn't trusted by default; no sudo needed for GPTK itself,
  just an `xattr`/`codesign` postflight). **This is what was used.**
  It reports itself as `wine-7.7 (Game Porting Toolkit 1.1)`. Despite
  shipping only a `wine64` binary (no separate `wine`/32-bit executable),
  wineboot's fixme output shows it loading
  `x86_32on64-unix/opengl32.dll.so`, confirming this build **does** carry
  Apple's wow64-style 32-bit-on-64-bit support, so it is able to attempt to
  run the 32-bit `Cwg2.exe`. Requires Rosetta 2 (already installed on this
  Mac; GPTK's cask caveat text asks for it but doesn't attempt to install it
  itself).

Binaries installed to:
- `/Applications/Game Porting Toolkit.app`
- `/opt/homebrew/bin/wine64`, `wine64-preloader`, `wineserver` (symlinked by the cask)

There is no 32-bit `wine` binary — only `wine64`. Use `wine64` for all
commands below (the task's example commands say `wine`; substitute `wine64`).

## Step 2 — prefix and file layout

```bash
export WINEPREFIX="$HOME/.wine-cwg2"
/opt/homebrew/bin/wine64 wineboot
WINC="$WINEPREFIX/drive_c"
mkdir -p "$WINC/game" "$WINC/cwg"
cp -R ~/git/cwg2/gamefiles/WIN95/. "$WINC/game/"
cp -R ~/git/cwg2/iso/CWG2DATA/. "$WINC/cwg/"
```

`wineboot` completed cleanly (only `fixme`/`err` noise typical of a fresh
Wine prefix — missing `Microsoft.Windows.Common-Controls` manifest, mount
manager not connected, `.NET`/mscoree registry lookups failing — none of
these are fatal for a DirectX-era 1997 game).

Result: `$WINC/game/` holds the original `WIN95` disc payload (`Cwg2.exe`,
`Civilwar.ini`, `Data.dat`, `Edll.dll`, `Mss32.dll`, `Smackw32.dll`,
`Wail32.dll`, etc. — including the incidental `Cwg2.exe_ghidra` reverse-
engineering directory that lives alongside it in this repo; harmless but not
needed by the game). `$WINC/cwg/` holds the ISO's `CAMPAIGN`, `MUSIC`,
`NETSAVES`, `PICS`, `SAVEGAME`, `SCENARIO`, `SOUND`, `SPREAD`, `VIDEO`
directories (confirmed the `.SMK` Smacker videos are present under
`$WINC/cwg/VIDEO`).

## Step 3 — rewritten INI

`$WINC/game/Civilwar.ini` was written with the five path lines changed from
`d:\cwg\` to `c:\cwg\` (exact content specified in the task), then copied to
`$WINC/windows/civilwar.ini` as well.

## Step 4 — launch attempts and troubleshooting

Base command:

```bash
export WINEPREFIX="$HOME/.wine-cwg2"
cd "$WINEPREFIX/drive_c/game"
/opt/homebrew/bin/wine64 Cwg2.exe
```

**Attempt 1 — plain launch.** Backgrounded, waited 25s, `screencapture`'d the
physical displays. `Cwg2.exe` (`wine64-preloader Cwg2.exe`) stayed running
(not crashed, not zombie), settled into a `sleeping` state at ~0.0% CPU (i.e.
sitting in a message loop, not spinning/crashing). `~/wine-cwg2.log` showed
only benign `fixme:coreaudio` noise, no errors, no "not a valid Win32
application", no missing-DLL messages. No game window was visible in the
screenshot.

**Attempt 2 — explicit virtual desktop via registry** (per the task's known
issue #1):

```bash
wine64 reg add "HKCU\Software\Wine\Explorer" /v Desktop /d Default /f
wine64 reg add "HKCU\Software\Wine\Explorer\Desktops" /v Default /d 640x480 /f
```

Relaunched the same way. `ps -ww` showed `explorer.exe /desktop` (no size
suffix — the registry-driven auto-desktop wrapping did not visibly pick up
the configured size on the process command line) still with no window
visible in a screenshot.

**Attempt 3 — explicit virtual-desktop invocation on the command line**
(bypassing registry auto-detection):

```bash
wine64 explorer /desktop=Default,640x480 Cwg2.exe
```

This produced the expected process tree (`explorer.exe /desktop=Default,640x480 Cwg2.exe`
visible verbatim in `ps -ww`), and macOS's window server
(`CGWindowListCopyWindowInfo`) confirmed a `wine64-preloader`-owned window
object did exist — bounds `{X=0, Y=617, Width=500, Height=500}`, layer 0,
alpha 1.0 — i.e. Wine did create *a* window (size 500×500, not the requested
640×480, so the size request wasn't honored either). However, that window
never appeared in the **on-screen** window list
(`kCGWindowListOptionOnScreenOnly`) and was not visible in `screencapture`
output on either of the machine's two physical displays, even though
`screencapture` was independently confirmed to correctly capture new GUI
windows (verified by opening TextEdit and seeing its window in the capture).
So: Wine registers a window with the WindowServer, but it is not actually
composited/shown on any real screen in this session — a display-routing
problem specific to this GPTK build/session, not a game crash.

Checked and ruled out along the way:
- `Mss32.dll`, `Smackw32.dll`, `Wail32.dll`, `Edll.dll` are all present next
  to `Cwg2.exe` (no missing-DLL condition arose in the log).
- No crash dialogs, no wine debugger ("winedbg") pop-ups in the log.
- Rosetta 2 is installed and functional (`arch -x86_64 /usr/bin/true`
  succeeds).
- The process consumes ~0% CPU while "running", consistent with it waiting
  quietly at a window/message loop (e.g. still on a splash/loading state)
  rather than being hung in a spin-loop or crashed.

**Not reached / not verified:** the actual main menu, the Smacck intro video,
or any other visual game state, because no window could be observed. No
`docs/oracle/main-menu.png` was captured as a result — the task's
instructions only call for that screenshot if the game is confirmed to reach
intro/menu.

## Conclusion for later stages

- **Wine build to use:** `gcenx/wine/game-porting-toolkit` (cask, currently
  `3.0-2`, reporting `wine-7.7 (Game Porting Toolkit 1.1)`). Install with:
  ```bash
  brew tap gcenx/wine
  brew trust --cask gcenx/wine/game-porting-toolkit   # tap isn't trusted by default
  brew install --cask gcenx/wine/game-porting-toolkit
  ```
  Requires Rosetta 2 (`softwareupdate --install-rosetta --agree-to-license`
  if not already present). No sudo/password prompt needed for this cask
  itself. It genuinely does carry 32-bit-on-64-bit ("wow64"/GPTK) support —
  confirmed via the `x86_32on64-unix` DLL loads at boot — so it is the right
  base to keep pursuing.
- **Prefix:** `~/.wine-cwg2`, laid out exactly as in Step 2/3 above. Re-running
  this task can reuse the existing prefix; nothing there needs to be
  recreated.
- **Open problem for whoever picks this back up:** the created Wine window
  is not visible on screen in this session, despite the process running
  cleanly. This smells like a macOS window-server/session issue specific to
  how this Mac's Wine/macdrv window is being composited (possibly related to
  running on a machine with two displays, or to the audit/session context of
  the shell that launched it), not a problem with the game data or Wine's
  32-bit support. Worth trying, in order of likely payoff:
  1. Launch `wine64 Cwg2.exe` from an actual interactive Terminal.app window
     (logged-in physically, not from an automated/background shell) and see
     if the window then appears normally — this would confirm/rule out a
     session-context issue vs. a genuine macdrv/GPTK bug.
  2. Try `WINEDEBUG=+macdrv` or `+d3d` domains for driver-level diagnostics.
  3. Try lower/other virtual-desktop sizes, or disabling virtual-desktop
     mode entirely and checking `kCGWindowListOptionAll` again for a
     differently-sized window once the game gets further into init.
  4. If GPTK's window compositing remains unreliable, revisit CrossOver
     itself (`brew install --cask crossover`, commercial, 14-day trial,
     confirmed installable via Homebrew on this machine) as a fallback,
     since it's the direct commercial ancestor of the now-deleted
     `wine-crossover` cask and has more mature Apple Silicon window
     handling.
- **Whisky is a dead end** as of this writing — its Wine-engine CDN
  (`data.getwhisky.app`) is offline (404), so `whisky create`/`whisky run`
  cannot download the engine needed to actually execute anything. Not worth
  retrying unless that infrastructure comes back or a fork (e.g. the
  community "Brandywine" continuation project) is adopted instead.
- **`wine-stable` is blocked by a `sudo`-requiring dependency
  (`gstreamer-runtime`)** in non-interactive environments. A human running
  this by hand, entering their password once at the `gstreamer-runtime`
  installer prompt, would likely get further with this path since it's a
  native x86_64 WineHQ build with full wow64 support running under Rosetta.

## Files touched by this task

- `$HOME/.wine-cwg2/` — the Wine prefix (not committed to the repo; lives in
  the user's home directory as instructed).
- `docs/oracle/setup.md` — this file.

## Addendum (Stage 5, 2026-07-08): GamePath fix applied — lists populate

The Stage 4 empty-battle/campaign-list issue is FIXED. Root cause and
diagnosis: docs/oracle/empty-lists-fix.md (`GamePath=c:\game\` fed the list
enumerators, which have no CDRootPath fallback). Applied the recommended
one-line fix — `GamePath=c:\cwg\` in BOTH
`~/.wine-cwg2-whq/drive_c/windows/civilwar.ini` (the copy the game reads) and
`~/.wine-cwg2-whq/drive_c/game/Civilwar.ini` (pre-edit backups saved beside
each as `*.bak-stage5`). Verified live: battle wells populate (~47
historical / ~166 alternate), campaigns show 17, and the Confederate-flag
crash is gone (confirmed downstream of the empty list). Battle-screen ground
truth from the same session: re/notes/battlefield.md. Current launch recipe: `./oracle.sh` at the repo root, a gitignored local script (machine-specific paths) that does

```bash
cd ~/.wine-cwg2-whq/drive_c/game && WINEPREFIX=~/.wine-cwg2-whq \
  "$HOME/oracle-wine/Wine Stable.app/Contents/Resources/wine/bin/wine" Cwg2.exe
```

Run from any other folder, Wine fails with "ShellExecuteEx failed: File not found."
