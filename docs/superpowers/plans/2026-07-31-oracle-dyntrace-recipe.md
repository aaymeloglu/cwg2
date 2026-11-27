# Oracle dyntrace recipe — morale/strength trajectory during a break (Stage 8 Wave 3)

**Purpose.** The port's triple-verified static formulas need ~29 attacks to
break a unit; the ORIGINAL game breaks one in ~5. That gap means a
load-bearing pin is wrong at runtime, not on paper — this recipe captures
what the real game's roster record actually does, attack by attack, so the
wrong pin can be localized. Two scripts do the work (`re/scripts/
dyntrace_modal_dump.py`, `re/scripts/dyntrace_decode_morale.py`); this doc is
just the exact sequence of commands to run them against the real game.

**Safety, up front.** This is read-only. Only run the dump script while the
game is sitting at a modal (turn-open or attack-result) — a paused modal's
message loop is idle, so lldb attaching there costs nothing and detaching
resumes it exactly as it was (the standing house convention: no watchpoints,
no `continue`, only bounded `memory read`). Never run it mid-animation.

## Step 0 — launch the game

```
cd ~/.wine-cwg2-whq/drive_c/game
WINEPREFIX=~/.wine-cwg2-whq "$HOME/oracle-wine/Wine Stable.app/Contents/Resources/wine/bin/wine" Cwg2.exe
```

(If that Wine app path or game directory has moved since the last session,
use whatever you last used successfully — the `.ini` resolves off the
current directory, so you must `cd` into the game's own folder first.)

Load **HARDEE1**, play the Confederate side.

## Step 1 — find the PID (once, from a second terminal)

```
pgrep -fi cwg2
```

If that comes back empty (some Wine builds don't give `Cwg2.exe` its own
distinguishable process name), try:

```
pgrep -fi wine
```

and use whichever PID is the one that actually holds the game window. Keep
that PID handy — you'll pass it to every dump.

## Step 2 — baseline dump (battle start, before any order)

At the very first turn-open modal, before touching anything, leave it open
and run:

```
python3 re/scripts/dyntrace_modal_dump.py --pid <PID> --label baseline
```

## Step 3 — the repro: attack Hall's Bde repeatedly

Target: **Hall's Bde** (unit id **2021**, Union, 17th/4th Division, 999 men,
hex 6856 at scenario start). Move a Confederate unit adjacent to it — Govan's
Bde (id 1010) starts at hex 6959, which is a few hexes away, not already
adjacent, so a move order will likely be needed first; whichever unit ends up
next to Hall's Bde is fine, the decoder identifies it by roster id from the
dump itself, you don't need to track which one by hand.

Attack. **At EACH result modal, leave it open** (don't click OK) and run:

```
python3 re/scripts/dyntrace_modal_dump.py --pid <PID> --label after-attack-1
```

incrementing the label each time (`after-attack-2`, `after-attack-3`, ...).
Keep attacking — same attacker if it's still able to, otherwise whichever
unit is adjacent next — until Hall's Bde breaks (routs or is destroyed; the
game will make this obvious, and the dump's `outcome` field will read
`2(routed)` or `5(destroyed)`).

## Step 4 — final dump, right after the break

One more dump, labeled `post-break`:

```
python3 re/scripts/dyntrace_modal_dump.py --pid <PID> --label post-break
```

Then quit the game normally.

## Where dumps land

`re/extracted/dyntrace-oracle-w3/` (gitignored — this is a local corpus, not
a committed artifact, same convention as the 2026-07-11 session). Each dump
writes `<timestamp>_<label>.{roster,scratch,combo,hexattacked}.bin` +
`.meta.json` + `.lldb_stdout.log`.

**When you're done: send the whole `re/extracted/dyntrace-oracle-w3/`
directory** (zip it or just hand over the path if working locally) — that's
everything needed to run the decoder.

## Decoding

```
python3 re/scripts/dyntrace_decode_morale.py --unit 2021 \
    re/extracted/dyntrace-oracle-w3/*.roster.bin
```

This prints Hall's Bde's field-by-field trajectory across every dump in
order (strength, origMen, the stat7-11 cluster, dugInFlags, the `+0xac`
outcome code, the `+0xd4`/`+0xd8`/`+0xcc` open combat-state shards), plus
each dump's modal/scratch globals (`g_AttackerCasualties`,
`g_DefenderCasualties`, `g_AttackerGlobalMoraleChange`,
`g_DefenderGlobalMoraleChange`, the combo-attack block). The `strength`
(`+0xbc`) row across the `after-attack-N` columns is the direct answer to
"how many real attacks did it take to break this unit" — that's the number
to compare against the port's ~29.

To identify a different unit by name instead of id:

```
python3 re/scripts/dyntrace_decode_morale.py --name "Hall" \
    --udt iso/CWG2DATA/SCENARIO/HARDEE1.UDT \
    re/extracted/dyntrace-oracle-w3/*.roster.bin
```

## If something goes wrong

If `dyntrace_modal_dump.py` reports lldb didn't produce all expected files,
it prints the path to that dump's `.lldb_stdout.log` — check that first (most
likely cause: the PID was wrong, or the process wasn't actually paused at a
modal). Don't retry with `sudo` or any elevated attach — report back with the
log contents instead.
