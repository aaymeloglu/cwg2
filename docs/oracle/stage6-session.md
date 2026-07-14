# Stage 6 — Live oracle session punch list

Task 15, Step 2. Side-by-side **port vs original** on BULL1, to settle the
fidelity items that could not be pinned statically. Andy at the keyboard.

**Ground rule (Andy's):** every flagged item below gets an explicit
**planned-vs-bug** answer — either "port matches / acceptable deviation" or
"real bug → fix." Nothing stays "probably fine."

**Not roll-equality.** The port uses its own RNG (deliberate, documented). We
compare *rule behavior* (legality, costs, directions, which rows appear, what
text says) and *outcome plausibility* (relative magnitudes, e.g. melee bloodier
than long-range) — never exact casualty numbers.

## Launch

- **Port (native):**
  `./build/cwg2 --data iso/CWG2DATA --scenario BULL1 --side 0`
  (boots straight into BULL1 as the Confederate/first player, skipping
  intro/menu/briefing. Drop `--scenario …` to get the full shell.)
  Verified loading — renders the battle map, Beauregard HUD, button bar.
- **Original (oracle):** your working Wine setup (WINEPREFIX
  `~/.wine-cwg2-whq`, the one used for Task 1 + the two dyntrace sessions).
  Load BULL1, Confederate side.
- **Capture:** screenshots as in Task 1 (drop into `re/oracle/`, gitignored).

---

## Part 1 — Original-only observations (no side-by-side; fastest)

These just need the *original* running; the port's behavior is already known.
Knock these out first — they're cheap and unblock several code fixes.

### O1 — File → New confirm modal wording  *(backlog N2)*
In the original, open the battle menu bar → **File → New**. Read the **exact**
confirm-dialog text and button labels.
- Need: the verbatim string. Port currently invents "Start a new battle? The
  current battle will be lost." Candidates in the string table: id 294 "Are
  You Sure?", id 406 "Do you wish to exit the board for %d victory points?".

### O2 — File → Exit behavior + wording  *(backlog N2 + N3)*
In the original, **File → Exit** (from within a battle).
- Need: (a) the exact confirm text (ids 115 "Exit the Game", 661 "Quit Civil
  War Generals 2"?); (b) **what it actually does** — quit the whole app, or
  return to a menu / scenario select? (c) does it mention **forfeiting victory
  points** (id 406)? The port currently routes Exit → scenario-select like New;
  the original may WM_CLOSE the app. This decides app-quit vs select-return.

### O3 — Menu-bar height  *(backlog N5)*
With the menu bar shown in the original, screenshot it. We need the bar's pixel
height (the map content shifts down by it). Port uses 18px (a guess for
`SM_CYMENU`). Just need the real value from a clean capture.

### O4 — Endgame report over a painted scene  *(backlog: DRAW.LBM legibility,
endgame headline ink, backdrop suffix)*
Play (or force) a BULL1 battle to an **end with a defeat/draw** so the original
shows its painted after-action report. Capture it. We need:
- Which **backdrop art** the per-battle report uses (does it have a `2`/`3`
  suffix, or the plain no-suffix scene?).
- The **body-ink** treatment on a *dark* scene (the DRAW painting is dark
  center-left where our text block sits — does the original use light ink? a
  drop shadow? a backing panel? or just place text over light regions only?).
- The **headline ink** (capture 60 shows it dark brown; the port draws it
  cream + shadow — confirm which the original uses on a live defeat/draw).

### O5 — Dig-in / Rest firepower delta  *(backlog N6)*
Pick an infantry unit in the original. Note its firepower estimate, then
**dig in** (and separately **rest**), and note the FP estimate after.
- Need: does digging-in raise the shown FP by ~+1, and does an out-of-line/
  marching formation lower it by ~−1 (per gameplay.md §8)? The port's estimate
  doesn't reproduce these — we need to see the real deltas to model them.

---

## Part 2 — Side-by-side BULL1 combat plausibility (port vs original)

Same opening in both. Compare *relative* casualty outcomes and which rows/
directions appear — not exact numbers. This is the fidelity core.

### S1 — weaponTypeFlag polarity ⭐ HIGHEST VALUE  *(backlog N1 item 2)*
This is the single most important thing to watch. There's a multiplier on
casualties keyed to the attacker's weapon class (melee vs long-range) whose
**sign we could not recover statically** — if inverted, every melee and
long-range attack's damage is swapped.
- Do it: in BOTH, run a **melee/charge** attack (e.g. a cavalry or infantry
  charge into an adjacent enemy) and separately a **long-range** attack (rifle/
  artillery fire at distance). Compare the *relative* bloodiness.
- Need the planned-vs-bug call: in the original, is melee/charge notably
  **bloodier** than standoff fire (expected), or the reverse? If the port shows
  the opposite relative ordering from the original → the polarity is inverted,
  and we flip it + re-record the determinism anchor.

### S2 — firePower gate conditions  *(backlog N1 item 1)*
The port applies certain firepower gates **always-on** (we couldn't trace their
real trigger). Watch for cases where the original clearly *doesn't* apply a
bonus/penalty the port does (or vice-versa) — e.g. a firepower value that looks
too high/low in a specific terrain or supply state.
- Need: any systematic over/under vs the original that points at a gate that
  should be conditional.

### S3 — Return-fire cover  *(backlog N1 item 3)*
When a defender **fires back** (the second exchange of an attack), watch whether
the original applies the defender's terrain cover to that return volley. The
port currently defaults it to "Natural" cover.
- Need: does the return volley in the original respect the shooter's cover, or
  a flat value?

### S4 — Elevation on sloped terrain  *(backlog N1 item 6)*
Run an attack **up/down a hill** (elevation difference) in both. The port
currently treats elevation as a no-op (=1.0).
- Need: does the original visibly reward the high-ground attacker / penalize the
  low one? If so we have an elevation term to model (data source is a Stage-8+
  item, but confirm the *effect* exists).

### S5 — Artillery-duel return-fire selection  *(backlog N1 item 7)*
Run an **artillery vs artillery** exchange. The port infers which attacks get a
return-fire round from code shape.
- Need: does the original give the expected counter-battery return round? Any
  attack type that gets a return volley in the original but not the port (or
  vice-versa)?

---

## After the session

Each answered item → Step 3: a fix (two-stage reviewed) or a documented
"acceptable deviation." Items that turn out to need deeper RE (e.g. an
elevation data model) get parked in the PR's deferred backlog. Then Step 4
gates, Step 5 PR.
