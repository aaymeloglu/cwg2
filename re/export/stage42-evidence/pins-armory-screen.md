# Stage 42 pins: the Armory screen's structure, input and modals

Scope: `ui_WeaponsWndProc` `004cb650` and its input side. Painting (`004cc100` and its tree, `004cd950`,
`004ceb10`, `004ce7a0`–`004ce910`) belongs to the painting pins; the purchase and availability formulas
belong to the logic pins. Labels: (bytes) = read in `disasm.py` output; (decomp) = read in
`re/export/decomp/`; (corpus); (oracle capture); (inferred). Coordinates are 640×480 framebuffer pixels.

Builds on `re/export/stage39-evidence/pins-armory-size.md` (the sizing doc) and pins-reload §9.
Scripts: `cursor_frames.py` (this folder) renders MOUSE02.LBM frames 0..12.

## Headline findings

1. **The three "list widgets" are not lists.** They are three bare kind-3 widgets (the original's
   `ui.c` scrollbar) in a compact mode (`+0x44 = 1`): 9×52 strips at x = 7/106/205, y = 371. Each one picks
   an index; the portrait beside it shows the pick. There are no rows. `ui/listbox` does not apply, and
   `ui/scrollbar` does not fit (16 px arrows, proportional thumb, page step). Port site: new.
2. **The cascade runs on hit-test, not on the scroll.** The wndproc re-derives corps, then division, then
   brigade only when `00447d60` returns nonzero, which is only for `WM_NCHITTEST` (0x84) in the client
   area (bytes). A scroll changes the bar; the selection follows at the next hit-test.
3. **A corps change does not reset the division bar.** `004ce590` selects division 0 but leaves the
   division widget's position alone (bytes). The division thumb can sit past its bar. Ruling candidate R1.
4. **The click table has 27 live rows**, not 30: rows 27–29 are all zero and can never hit (bytes). Its
   trailing five columns (`+0x14..+0x24`) have no reader (bytes).
5. **Toggle `0xb` is the brigade panel**, (292,367) 143×59: it swaps the stat block (`004cc540`) for
   `004ceb10`. Toggles `0x1e..0x20` are the three portraits: 1 = portrait, 0 = ratings (`004cd950`). So the
   sizing doc's "leader-ratings overlay `004ceb10`" is wrong: the ratings are `004cd950`; `004ceb10` is
   the brigade panel's other view (decomp: `004cc100`, `004cd3c0`).
6. **`[0x4f2908] = 004cb520` is a cursor filter, not idle work.** `input_CursorIdForUiMode` `0044e6c0` is its
   only caller. It turns the hover cursor off over disabled controls. This corrects pins-reload §9's
   "idle hook" (decomp, bytes).
7. **#208 is answered: neither modal draws `rand()`.** Prompt 399 calls `0047bff0` → `ui_MsgBoxCreate`
   directly (bytes `4cb9e8`); only the tips modal goes through `00483e50`. Its AI auto-answer
   `00477660` case 0x66 returns 1 with no draw. `ui_MsgBoxCreate` draws nothing either; its only
   auto-dismiss is gated on `[0x4fc768]`, which `0045c1e0`, `00460550` and `004b55a0` set to 1 and clear
   again around their own boxes, so it is 0 in the Armory (decomp, `--xref 4fc768`). So in an
   AI-versus-AI campaign the original **waits for a human** at prompt 399.
   - This also corrects audit-s41 N1: its first `rand()` path (`00483e50 → 00477660`) is the tips modal,
     not 399, and that path draws nothing. N1's second path, the dismissal mint `004ceac0 → 00462f90`,
     stands, but is human-driven (logic pins).
8. **No speech starts in the Armory.** The only audio calls in `004cb4c0..004cfacf` are `audio_PlaySfx`
   (rows 3 and 4) and one `audio_StopSpeech` (`4cba77`) on the Ctrl-W done path (bytes).
9. **Phase 0x3da plays music id 13**, a four-tune row (decomp, `0043cce0`).

## 1. `ui_WeaponsWndProc` `004cb650` (bytes `4cb650..4cb9d4`, cases to `4cc0f0`)

### Dispatch order (bytes)

1. **Click table first.** `004cf480(hwnd,msg,wp,lp)`. On `WM_LBUTTONDOWN` it hit-tests the 30 rows and
   `SendMessage(hwnd, 0x508, id, 0)` for the first hit, then the wndproc returns 1.
2. **The widget list** `[0x5054f4]` through `00447d60`. If that returns nonzero, run the cascade check
   (§2.3) and return 1.
3. **The message switch:**
   - `WM_CREATE`: see below.
   - `WM_DESTROY`: see below.
   - `WM_PAINT` (0xf) and 0x503 (the generic repaint the modal boxes send): paint.
   - `WM_ERASEBKGND`: return 1.
   - 0x84 and `WM_MOUSEMOVE`: `input_HandleMouseMessage`.
   - 0x508: the command switch (§3).
   - Anything else: `DefWindowProcA`.

No `WM_TIMER`, no key or char message, and no `WM_COMMAND` (bytes). **The original Armory has no keyboard
input.**

`00447d60` (bytes `447d60..447ea1`):
- 0x84 and 0x200 return `input_HandleMouseMessage`'s value.
- 0x201, 0x202 and 0x505 route to the widgets and return 0.
- `input_HandleMouseMessage` (bytes `44f840`) returns 0 for 0x200, and `DefWindowProc`'s HTCLIENT (1)
  for 0x84.

So the cascade check runs only on `WM_NCHITTEST`. Windows sends that before each mouse message, but not
under `SetCapture` (a pressed scroller), so the selection catches up at the first mouse message after
release. The Win32 part is inferred; Wine may differ (oracle ask).

**Port rule:** run the cascade check (§2.3) at the top of every mouse event (move, down, up) that arrives
while no stepper is pressed, before dispatching the event. While a stepper is held, the thumb moves but the
selection does not; the first event after release applies the final position. Clicks therefore see a
settled selection, as the original's `WM_NCHITTEST`-before-`WM_LBUTTONDOWN` order gives.

### WM_CREATE, in order (bytes `4cb76a..4cb953`)

1. `004c4860`: the OS window title. In 0x3da this is string 679, "Civil War Generals II     %s    Army
   Supply = %d", with the campaign name (or "") and `[0x7d0fa8][side]` (decomp). Port: none (issue draft
   D1).
2. `[0x4f2908] = 0x4cb520`, the cursor filter (§4.2).
3. Allocate `bigWeapBuffer`, 0x4b000 bytes; the assert is at pc_weap.c line 0xf5.
4. Decode, each through palette `0x5f41a0`:
   - `weappart.lbm` → `[0x5f44e8]`;
   - `weappurc.lbm` → `[0x5f4164]`, the backdrop the paint copies;
   - `weap_big.lbm` → `bigWeapBuffer`.
5. `004ce090` cuts the sprite sheets:
   - 26 sprites from `weappart` into `0x505518`, with rects from the table at `0x4fe540` (stride 20; §2.4);
   - the `weap_big` grid of 174×22 cells, 3 columns × 21 rows, into `0x505bf0`.
6. Build the three widgets: `004d8aa0(0, 0x4fe748, [0x5f4164], 0x505518, 3)`, then `00448160(list, 0/1/2)`
   → `[0x5064cc]` corps, `[0x505480]` division, `[0x505be8]` brigade. Set `+0x44 = 1` on each.
7. `00486ae0(hwnd)`: the default palette, a black frame, present.
8. `render_SetPaletteRange(0x5f41a0, 10, 0xec)`.
9. `004cdf50`, the init (§2.3).
10. Paint on, `[0x5054f0] = 0`. Last-seen positions `[0x515460/64/68] = 0xffffffef` (−17), so the first
    hit-test runs the whole cascade.
11. `InvalidateRect`, then `SendMessage(WM_PAINT)`: the screen is painted before the tips modal.
12. The tips modal (§5.1).
13. `[0x4fe53c] = 1`.

### WM_DESTROY (bytes `4cb956`)

- Frees `bigWeapBuffer`.
- If `[0x5e05dc] == 0`, clears the framebuffer and presents (black).
- It does not free the two weapon maps, the stock or the widget list (leaks; not ported).

### Paint (`4cbfaa`, decomp)

- Skipped while `[0x5054f0]` (done pressed) or `[0x5e05dc]` is set.
- Otherwise: copy the backdrop `[0x5f4164]`, run `004cc100`, then blit. Every 0x508 command falls through to
  this paint (the jump table's tail is the paint label), so each click repaints at once.
- Port: the port renders every frame, so nothing to do.

## 2. The three chain-of-command scrollers

### 2.1 Construction and geometry (bytes)

`0x4fe748` holds 3 × {id, x, y, w, h}:

| idx | id | x | y | w | h | list |
|---|---|---|---|---|---|---|
| 0 | 0 | 7 | 371 | 9 | 52 | corps |
| 1 | 1 | 106 | 371 | 9 | 52 | division |
| 2 | 2 | 205 | 371 | 9 | 52 | brigade |

`004d88d0` sets the widget fields:
- `+0` next, `+4` kind = 3, `+0x18` id;
- `+8/+0xc/+0x10/+0x14` = x, y, w, h;
- `+0x28 = 1`, `+0x30` = backdrop.

`004d8aa0` zeroes the 0x48-byte record and sets `+0x34` = sheet `0x505518`. Fields the Armory never
writes (bytes, a scan of every store in `4cb4c0..4cfad0`):
- min `+0x1c` = 0;
- page `+0x38` = 0;
- linked widget `+0x40` = 0.

The Armory writes only max `+0x20`, position `+0x24` and `+0x44`.

Kind 3's entries in the widget vtable `0x4f2488 + 3·0x10` (bytes): handler `00448b00`, paint `004489c0`,
hit `00447d00` (inclusive rect, x..x+w, y..y+h), destroy `00447d40`.

### 2.2 Kind-3 behaviour in compact mode (`+0x44 = 1`) (bytes `4489a0..448c6a`; decomp `448c80`, `448dc0`)

Below, `range = max − min`, `pos` is `+0x24`, and `rel` is y − widget.y.

- **Paint** (`004489c0` → `448aa0`):
  - No background restore (`00448380` is skipped) and no arrow sprites: the arrows are in the backdrop art.
  - If `range != 0`: draw thumb sprite **18** (9×4, at (366,118) in weappart) at
    `(x, y + w + (h − 2w − 4)·(pos − min) / range)` = `(x, 380 + 30·pos/range)`.
  - If `range == 0`: nothing.
  - The `004cc100` paint calls the corps and division widgets only when the mode is 0, and the brigade
    widget always. The track sprite 19 (13×58) is drawn at x = 5/104/203, y = 369 by `004cd3c0` (painting
    pins).
- **Part hit-test** (`00448c80`, given the inclusive rect hit):
  - `rel < w` (rel 0..8): **1**, up.
  - `rel > h − w` (rel 44..52): **2**, down.
  - `range == 0`: **0**, nothing.
  - Otherwise, with `t = (h − 2w − 4)·(pos − min)/range + w − 4`: `t ≤ rel ≤ t + 12` gives **5** (thumb);
    `rel > t + 12` gives **4** (page down); `rel < t` gives **3** (page up).
- **Press** (0x201, handler `448c19`):
  - `part = hit`, `[0x5024d0] = part`, `+0x3c = part`. Repaint if part ≠ 0.
  - The press itself does not move the value.
- **Step** (0x200 mouse move or 0x505 tick to the captured widget, `448b4b`):
  - Gate: `004485b0(w, 200)` passes when `timeGetTime() − w.+0x2c > 200 ms`, and then stamps `+0x2c`.
    Non-compact widgets use 31 ms.
  - Unless dragging (part 5), recompute the part under the pointer. If it differs from the pressed part
    `[0x5024d0]`, the part becomes 0.
  - Delta: part 1 → −1; 2 → +1; 3 → −page; 4 → +page; 5 → `00448dc0(x,y) − pos`. **The page is 0, so the
    trough does nothing.**
  - `pos = clamp(pos + delta, min, max)` (`00447c80`: below min gives min, at or above max gives max).
  - On a change of value or part: repaint the widget (`00448120`) and present its rect.
- **Drag** (`00448dc0`): `pos = ((h − 33)/2 + (rel − 16)·range)/(h − 33) + min` = `(9 + (rel − 16)·range)/19`.
  - This is the non-compact geometry: rel 16..35 maps to 0..range, while the paint puts the thumb at rel
    9..39. Harmless; port the formula.
  - C division truncates toward zero.
- **Release** (0x202): part = 0, repaint, `[0x5024d0] = 0`.
- **Where 0x505 comes from:** `main_IdleTick` `004d2e70` → `004480c0` sends 0x505 every idle pass, with the
  cached mouse position. So holding still repeats: the first step comes at the first tick after the press
  (once 200 ms have passed since the last step), then one step every 200 ms.
- **Capture:** `00447d60` takes `SetCapture` on 0x201; `00447eb0` routes 0x200, 0x505 and 0x202 to the
  captured widget, and 0x202 releases capture.
- **Smear (not ported):** with no background restore, a moving thumb leaves a trail until the next full
  paint (inferred from the paint path). This is a Win32 incremental-paint artifact.
- **Port site: new.** A small `ui/` (or Armory-local) "stepper" with min, max, pos, the pressed part, the
  last step time, and these exact geometry rules. It needs a time source: see §6.4, overlays get no
  `update()`.

### 2.3 The cascade (bytes `4ce590..4ce79e`, decomp)

| Function | Does |
|---|---|
| `004ce590(i)` corps | `004ae6f0` rebuilds the corps list. Clamp i to `[0, n−1]`, `[0x51547c] = i`. If i < 0, all three orgs become −1; return. Else corps org `[0x515470] = list[i]`, `004ae790(corps)` builds the divisions, then `004ce610(0)`. Corps widget max = n − 1 in mode 0, else 0. **Does not touch the division widget's position.** |
| `004ce610(i)` division | Clamp, `[0x515480] = i`. If i < 0, division and brigade become −1. Else division org `[0x515474] = list[i]`, `004ae830(div, mode)` builds the brigades, `004ce6a0(0)`, **brigade widget pos = 0**. Division widget max = n − 1 in mode 0, else 0. |
| `004ce6a0(i)` brigade | Clamp, `[0x515484] = i`. If i < 0, brigade = −1. Else brigade org `[0x515478] = list[i]`, `004cde90` rebuilds the weapon cards, **selected card `[0x515494]` = the current weapon's card index, page `[0x515488]` = that index rounded down to a multiple of 12**. Then `004cde90` again. If mode ≠ 0 and a brigade is selected: corps org = brigade `+0x94`, division org = brigade `+0x9c`, and the corps and division widgets' max = 0. Brigade widget max = n − 1 (0 when none). |
| `004cf6d0/700/730` | Called from the wndproc when a widget's pos ≠ its last-seen `[0x515460/64/68]`. Run the matching function above on the pos, store the pos as last seen, `InvalidateRect`. |

What each list holds (decomp `004ae6f0/790/830`; the f24 reads are pinned in pins-writeback.md §5, and
the logic pins own the predicates):
- **Corps:** player-side orgs with echelon `+0xd4 == 0` that have a brigade with `+0x94 ==` this corps and
  f24 `+0xe4 != 0`.
- **Divisions:** echelon 1 orgs with `+0x94 ==` the corps that have such a brigade with `+0x9c ==` this
  division.
- **Brigades:** player-side echelon 2 orgs with f24 set, where:
  - mode 0: `+0x9c ==` the division;
  - modes 1/2/3/4: the unit type's class `+0x2c` is 1/5/3/7 (infantry, cavalry, specialists, artillery).

**Dependency.** Every list reads f24. Today the port never rebuilds f24 at a battle load (`004ae240`,
#207 item 1). Both the mid-battle and the between-battles Armory depend on that being ported.

**Init `004cdf50` (bytes `4cdf50..4cdfe8`):**
1. Reset the org-delta `+8` "dismissed" flag of orgs 0..99 (`cmp eax,0x4b0` before the store, so 100
   rows).
2. `004ae460(side)`, the stock.
3. Allocate the two weapon maps.
4. `004ce590(0)`, `004cde90`.
5. Then: page = 0, mode = 0, **selected card = 0** (this overrides `004ce6a0`'s pick), portraits
   `[0x51549c/a0/a4] = 1`, brigade view `[0x515498] = 0`.

**The 100-row reset is redundant (answers #207 item 2).** The only writers of org-delta `+8` are the
Armory's `004cea00/60/c0`. Otherwise the table is zeroed: calloc in `004ab480` each interlude, and zeroing at
every battle load (`004ae240`) and `.SAF` load (`004ae3c0`). `004aae70` writes only `+0`/`+4`
(pins-gaps §2.1, pins-interlude §2.1).
- Between battles, the Armory opens once per interlude, on a table zeroed that interlude.
- Mid-battle, the Dismiss gates are false, so `+8` is never set.

So no row ≥ 100 can carry a flag into an Armory open. Port: zero every row, or none; the result is the
same.

Steps 4 and 5 interact:
- Because the last-seen positions start at −17, the first hit-test re-runs `004ce590(0)` → `004ce6a0(0)`,
  which puts the selection back on the current weapon. In practice, the card that is selected before the
  mouse first moves is card 0. Capture 46 shows "$0" for the selection cost, which fits either reading.
- `004ce590(0)` runs **before** the mode is reset. On a second visit in one run, the first build uses the
  previous visit's filter, and the first hit-test repairs it.
- Port: reset the mode first. The state is the same once the pointer has moved (inferred).

**Quirk R1 (ruling candidate): the division thumb is not reset on a corps change.** Worked example: corps
A has three divisions. The player scrolls the division bar to the third (pos 2, max 2, thumb at y = 410),
then scrolls corps to B, which has two divisions.
- B's first division is selected and shown, and the division max becomes 1.
- The thumb keeps pos 2, so it is drawn at y = 380 + 30·2/1 = **440**, below the bar (which ends at 423),
  on the wood beside the Dismiss row.
- Last-seen equals pos, so nothing re-cascades.
- The first press of either arrow gives `clamp(1 or 3, 0, 1) = 1`, so up and down both select the
  **second** division.

It is harmless: nothing is lost, the selection is always the one shown, and play is not broken. Default:
port it faithfully. Andy may rule to reset the bar.

**Scrollers under a filter (harmless, falls out).** In modes 1–4 the corps and division widgets stay in
the widget list and keep their pos, with max 0 and no paint.
- A press on a hidden arrow clamps pos to 0.
- If pos was nonzero, the next hit-test runs the matching cascade function. Either way it reselects the
  **first brigade of the filtered list** (the filtered build ignores the division).
  - A corps press (`004ce590(0)`) zeroes both remembered chain indices, `[0x51547c]` and `[0x515480]`.
  - A division press (`004ce610(0)`) zeroes only `[0x515480]`.
  - Leaving the filter later lands on those indices.
- Port: keep the hidden scrollers hit-testable with max 0. A press there plays nothing.

**Leaving a filter keeps a stale corps.** Cases 3–6, when leaving:
- Restore the corps widget (max n−1, pos `[0x51547c]`) and the division widget (max, pos `[0x515480]`).
- Mode = 0, `004ce610([0x515480])`, repaint all three widgets.

The corps org `[0x515470]` is **not** restored: it stays the last filtered brigade's corps (`+0x94`), so
the corps portrait, and corps Dismiss, act on that corps until the corps bar moves. Harmless: what you see
is what Dismiss acts on. Port it faithfully.

### 2.4 Port mapping

- **Not `ui/listbox`:** there are no rows.
- **Not `ui/scrollbar` as it stands:** 16 px arrows, a proportional thumb with a minimum of 12, track paging
  and Win95 chrome all differ.
- **Wood style:** not involved; the art is weappart sprites over the backdrop.
- New stepper as in §2.2. Three instances: rects (7,371), (106,371), (205,371), 9×52 inclusive; thumb
  sprite 18; arrows in the art.

The weappart cut table `0x4fe540` (bytes; {x, y, w, h, flag}; flag 1 = transparent) holds the sprites
that the input side needs:

| # | Rect | Use (from the call sites) |
|---|---|---|
| 9 | (391,0) 57×18 | Dismiss |
| 10 | (448,0) 57×18 | Dismiss, pressed |
| 11 | (505,0) 57×18 | Dismiss, disabled |
| 12 | (183,29) 35×22 | Previous page |
| 13 | (218,29) 35×22 | Next page |
| 14 | (253,29) 35×22 | Next page, pressed |
| 15 | (288,29) 35×22 | Previous page, pressed |
| 18 | (366,118) 9×4 | Scroller thumb |
| 19 | (0,420) 13×58 | Scroller track |
| 20 | (13,420) 71×58 | Portrait frame |
| 24 | (0,56) 65×60 | Purchase |
| 25 | (66,56) 65×60 | Purchase, pressed |

Sprites 1–8 (26×22) are the filter buttons; 16, 17 and 21–23 are for the painting pins.

## 3. The click table `004cf480` and the 0x508 commands

### 3.1 The rects (bytes, `0x4fe788`, stride 0x28: {id, x, y, w, h, 5 unread dwords})

`004cf4e0` is half-open: `x ≤ px < x+w`, `y ≤ py < y+h`, using signed 16-bit lParam halves (bytes
`4cf4e0`). The first hit in row order wins; no live rows overlap.

| Row | Id | x | y | w | h | Control |
|---|---|---|---|---|---|---|
| 0 | 0 | 600 | 441 | 34 | 17 | done |
| 1 | 1 | 5 | 345 | 35 | 22 | previous page |
| 2 | 2 | 600 | 345 | 35 | 22 | next page |
| 3 | 3 | 82 | 345 | 26 | 22 | filter: infantry (mode 1) |
| 4 | 5 | 136 | 345 | 26 | 22 | filter: artillery (mode 4) |
| 5 | 4 | 109 | 345 | 26 | 22 | filter: cavalry (mode 2) |
| 6 | 6 | 163 | 345 | 26 | 22 | filter: specialists (mode 3) |
| 7–9 | 7/8/9 | 21/121/221 | 440 | 57 | 18 | Dismiss corps / division / brigade leader |
| 10 | 10 | 509 | 367 | 62 | 58 | purchase |
| 11 | 11 | 292 | 367 | 143 | 59 | brigade panel (toggles `[0x515498]`) |
| 12–23 | 0x12..0x1d | x = 24/228/432; y = 18/103/188/273 | | 180 | 67 | the 12 weapon cards, row-major |
| 24–26 | 0x1e/0x1f/0x20 | 21/121/221 | 369 | 69 | 57 | corps / division / brigade portrait toggles |
| 27–29 | 0 | 0 | 0 | 0 | 0 | dead: x+0 ≤ px fails, never hit |

Left to right, the filter buttons are ids 3, 4, 5, 6 at x = 82, 109, 136, 163 (infantry, cavalry,
artillery, specialists). This matches the help ids: 0x817 at 82, 0x819 at 109, 0x818 at 136, 0x81a at
163 (§4).

### 3.2 Command effects (0x508 wParam; jump table `0x4cc090` indexed by bytes at `0x4cc0d4`; bytes for
cases 0 and 7, decomp for the rest)

SFX rows (corpus SOUNDFX.TXT): **3 = Butpress.wav**, **4 = No_sir.wav**.

**Press flash `004cf760(downSpr, upSpr, sheet, x, y)`:** play SFX 3, draw `downSpr` at (x,y), present, wait
60 ms, draw `upSpr`, present, wait 60 ms. It blocks, and runs before the command's effect.

| Id | Gate | Effect | SFX / flash |
|---|---|---|---|
| 0 done | Campaign (`[0x4fe538] == 0`): string 399 yes/no; No (7) does nothing | §6.1 | flash `[0x5812e0]`/`[0x5812e6]` from sheet `0x583010` at (600,441), so SFX 3 |
| 1 previous page | page ≠ 0, else nothing at all | page = max(page − 12, 0) | flash 15/12 at (5,345) |
| 2 next page | page + 12 < card count, else nothing | page += 12 | flash 14/13 at (600,345) |
| 3/4/5/6 filter | none | If the mode is already this one, leave it (§2.3). Otherwise mode = m (1/2/4/3), `004ae830(0,m)` (all player brigades of that class), `004ce6a0(0)`, brigade widget pos = 0. Either way page = 0. | SFX 3, no flash |
| 7/8/9 Dismiss | `004ce9d0/a30/a90`: false mid-battle, false when the delta table is null, else `delta[org].+8 == 0` | `004cea00/60/c0`: `combat_DrlSelectAndReplaceLeader(org, −1)`, then `delta[org].+8 = 1`. **No confirm box** (bytes `4cbe56..4cbe96`). | Gate false: SFX 4. Pass: flash 10/9 at (21/121/221, 440) |
| 10 purchase | The selected card must be in `[0, count)`, else nothing. Then: mid-battle → string 681; `funds + cost < 0` → string 220 | Gate order only here; the arithmetic is the logic pins'. Flash, then funds += trade-in, org `+0x60/+0x5c` = the new weapon, stock ±1, `004c4860` (window title). | flash 25/24 at (508,368); refusals are notices with no SFX |
| 11 (0xb) | none | `[0x515498] ^= 1`: stat block ↔ `004ceb10` | none |
| 0x12..0x1d card | page + idx < count (`004cb4c0`) | selected = page + idx | none |
| 0x1e/0x1f/0x20 | none | `[0x51549c]` / `[0x5154a0]` / `[0x5154a4]` ^= 1 (portrait ↔ ratings) | none |
| 0xc..0x11 | — | no case: falls to the paint | — |

Port site: new `shell/screens/armory_screen.*`. Dismiss calls the org-keyed `selectAndReplaceLeader` entry
(`rules/leader_replacement.*`; the logic pins own it).

**Dismiss with nothing selected.**
- `004ce9d0`/`a30`/`a90` index the delta table by `[0x515470]`/`[0x515474]`/`[0x515478]`, which can
  be −1. That reads the dword at table − 4 (decomp).
- The paint's sprite choice (`004cd3c0`), the help rule and the cursor filter read the same dword.
- **When it happens:** between battles, whenever the brigade is −1. The easy case is a filter for a class
  the army lacks: `004ae830(0,m)` gives 0 rows, so `004ce6a0(0)` sets the brigade to −1, while the corps
  and division stay set. Rarer: a corps with no listed division.
- **What the dword is:** the table comes from `004df330` = `HeapAlloc(heap, HEAP_ZERO_MEMORY, 36000)`
  (decomp). The dword before a Win32 heap block is the allocator's in-use header (Win9x size and flags; NT
  `HEAP_ENTRY` flags with the busy bit; Wine's `ARENA_INUSE` magic). It is never 0 for a live block
  (inferred, platform knowledge, not bytes).
- So the gate is false in practice: SFX 4, sprite 11, a blank help line and the hand cursor.

Port: treat org −1 as gate false. That is the faithful port, not a deviation.

## 4. The help bar, cursor areas and the cursor filter

### 4.1 The 45 message-bar areas (`state_BuildPhaseControls` `0043d060` case 0x3da, decomp lines 283–373)

The areas are registered on window `0x7b`, the full-screen GenericWindowClass. `input_HitTestMsgBarAreas`
returns the first match, with inclusive bounds (unit-panel-strip.md "Toggle hints"). Strings come from
`input_HandleMsgBarCommand` `0042a150`'s slot reads, resolved with `string_slot.py`.

**The table below is in registration order, and the port must keep it.** Inclusive areas share edge rows:
- the scroller strips at y = 382 and 413/415;
- the stat column at y = 389 and 406.

On a shared edge, the first registered area wins.

**Dispatch.** `input_RouteMsgBarHover` `0044fa80` dispatches **only when the area id changes**: `[0x4f2930]`
is written only there (bytes, xref `44faa3/44faca/44faf0`). So the text, and `004cf890`'s swaps, are
evaluated on entering an area and then latched. **After a filter or page click the bar keeps its old text
until the pointer enters another area** (as in #144).

Before the switch, `004cf890` (decomp) rewrites the id in phase 0x3da. "Blank" means −1, which resets the
bar to its background.

| Id | Rect x0,y0–x1,y1 | String | `004cf890` rule |
|---|---|---|---|
| 0xcc2..0xccd | cards: x 24–198 / 228–402 / 432–606; y 18–64 / 103–149 / 188–234 / 273–319 (row-major) | 138 "Select a weapon to purchase" | blank if the card does not exist (`004cb4c0`) |
| 0x803 | 5,345–40,367 | 126 "Get previous page of information" | blank if page = 0 |
| 0x802 | 600,345–635,367 | 125 "Get next page of information" | blank if there is no next page |
| 0xccf / 0xcd0 / 0xcd1 | 21,440–78,458; 121,440–178,458; 221,440–278,458 | 141 "Dismiss this Leader" | blank if that Dismiss gate is false (always mid-battle) |
| 0x817 | 82,345–108,367 | 134 "Purchase Weapons for Infantry" | becomes 0xcce (670 "Purchase Weapons for All Unit Types") in mode 1 |
| 0x819 | 109,345–135,367 | 136 "…for Cavalry" | 670 in mode 2 |
| 0x818 | 136,345–162,367 | 135 "…for Artillery" | 670 in mode 4 |
| 0x81a | 163,345–189,367 | 137 "…for Specialists" | 670 in mode 3 |
| 0xcbc | 21,369–90,426 | 671 "Corps Commander, Press to Toggle Data" | blank if no corps |
| 0xcd2 / 0xcd3 / 0xcd4 | 4,369–17,382; 4,415–17,428; 4,382–17,413 | 711 "Previous Corps" / 708 "Next Corps" / 709 "Select a Corps" | blank if no corps, or in mode ≠ 0 |
| 0xcbd | 121,369–190,426 | 672 "Div. Commander, Press to Toggle Data" | blank if no division |
| 0xcd5 / 0xcd6 / 0xcd7 | 104,369–117,382; 104,415–117,428; 104,382–117,413 | 714 / 712 / 713 (Previous / Next / Select a Division) | blank if no division, or in mode ≠ 0 |
| 0xcbe | 221,369–290,426 | 673 "Unit Commander, Press To Toggle Data" | blank if no brigade |
| 0xcd8 / 0xcd9 / 0xcda | 204,369–217,382; 204,415–217,428; 204,382–217,413 | 717 / 715 / 716 (Previous / Next / Select a Brigade) | blank if no brigade |
| 0x408 / 0x40a / 0x409 | 295,371–323,389; 295,389–323,406; 295,406–323,423 | 96 "Movement Points Remaining" / 98 "Unit's Supply Points" / 97 "Unit's Firepower" | blank while `[0x515498] != 0` |
| 0x402 / 0x401 / 0x400 / 0x403 | x 324–344 / 352–372 / 380–400 / 407–427; y 371–423 | 101 Organization / 100 Health / 99 Morale / 102 "Unit Type" | blank while `[0x515498] != 0` |
| 0xcbf | 203,345–377,367 | 674 "Selected Brigade's Current Weapon" | blank if no card is selected or no brigade |
| 0xcc0 | 442,368–505,439 | 675 "Army Supply" | none |
| 0x820 | 508,368–573,428 | 143 "Purchase the Selected Weapon" | none |
| 0xcc1 | 574,368–637,439 | 676 "Bullet Cost for Full Supply" | none |
| 0x804 | 600,441–635,459 | 127 "Exit this screen and continue" | none |

That is 12 + 2 + 3 + 4 + 4 + 4 + 4 + 7 + 5 = 45.

For 0x400–0x40a, `input_IsHoverCmdBlocked` `0042ae30` returns true for any window that is not a battle
panel, so these show (decomp). The battle HUD port leaves strings 96–102 unported; the Armory needs them
verbatim.

**Where the text draws.**
- The bar is MessageBarClass `0x348` at (301,439) 252×19 (`ui_RegisterUiWindows` `00440270` case
  0x3da, decomp).
- `input_DrawMsgBarText` `0042acc0` draws the background sprite byte `[0x4f2db0]` from sheet `0x5815d0`,
  then the text at +(20,6), that is (321,445), in font `[0x5f28d4]`.

Port: as `CommandTentScreen::render` does (`ctx.menuFont->drawTextPreserve` at window + (20,6)), latching
on area change as `BattleHud::handleEvent` does (#144). Strings are hardcoded verbatim, as the HUD does.
Port site: armory_screen.cpp (new table).

### 4.2 Cursor areas and the cursor filter

**The areas.**
- 42 `input_AddCursorArea(…, 6, …)` calls, one per message-bar area except 0xcbf, 0xcc0 and 0xcc1, with
  the same rects (decomp).
- Cursor id 6 → `input_DefineCursorShape(6, 32, 32, 5)` (`0044f3f0`) → **frame 5** of MOUSE02, a white
  sabre. Elsewhere the cursor is id 0 → frame 0, the hand.
- Frames read with `cursor_frames.py`: 0, 2, 4, 6, 8 and 10 are hands; 1, 3, 5, 7, 9 and 11 are sabres
  (corpus).
- `input_OnMouseMove` shapes the cursor with def `+0xc` (decomp `0044e4f0`, `input_ShapeCursor`).

**The filter `004cb520`** (bytes; jump table `0x4cb604`, index bytes `0x4cb630`, decoded with `va.py`).
- It ignores its argument.
- It scans the 30 click rows for the first that holds the cached mouse position. If none holds it, it
  returns 1 (sabre allowed).
- Per id:
  - 0, 3–6 and 10: keep scanning, which in effect means enabled.
  - 1: page ≠ 0. 2: there is a next page.
  - 7/8/9: the Dismiss gates.
  - 11 and 0x20: a brigade is selected. 0x1e: a corps. 0x1f: a division.
  - 0x12..0x1d: the card exists.
- A 0 return leaves the cursor as the hand.
- So the sabre shows over enabled controls and over the hidden scrollers in filter mode (no click row
  covers them).

`[0x4f2908]` is cleared only by done. Caveat: the area path runs only while the UI mode `[0x5f4e48]` is 0.
The Armory never writes it (bytes, `--xref 5f4e48`). The tent sets 7 on create and restores its saved
value on destroy (decomp `004caeb0`), and the message box sets 1 and restores it (`0047c010`). So in the
Armory it holds the battle's mode from before (0 outside an order; inferred) or the interlude's.

Port: in `handleEvent(MouseMove)`, use `setShape(5)` when the point is in one of the 42 areas and the
filter passes, else `setShape(0)`. This is the `MainMenuScreen::updateCursor` pattern.

## 5. Modals

### 5.1 Tips, string 721 (bytes `4cb8f6..4cb93e`; decomp `00483e50`, `00486b50`)

- **Shown when:** `[0x5f44f4] == 0` (the hideWPInstructions pref) and `[0x4fe53c] == 0` (once per run).
  It shows mid-battle too: capture 46 is mid-battle at Bull Run (oracle capture).
- **The call:** `00483e50(msgId 0x66, mode 3, style 4 = MB_YESNO, caption 0x4ed22c = "", fmt = the 721
  text)`. The text is the format string, and 721 has no `%`.
- **Who answers:**
  - With no network, and in an AI-context game type (`00486e00`: types 0/1/2/10/11/12) without autoplay,
    the human sees it.
  - With autoplay, `00477660(0x66)` answers 1 (OK), with no `rand()` and no INI write.
- **Effect:** if the return is 7 (No), `WritePrivateProfileStringA("main", "hideWPInstructions", "1",
  %WINDIR%\civilwar.ini)`.
  - The INI path is built in `00486b50` from the Windows directory plus `"\civilwar.ini"` (`0x4f9b24`).
  - The in-memory `[0x5f44f4]` is not updated. It is read only at startup (`00486cb7`), and only if the
    INI exists. Its only other reader is `4cb8f8` (bytes, xref).
  - The oracle's civilwar.ini has no such key, so the tips show on every run there (corpus).
- **After the check:** `[0x4fe53c] = 1` unconditionally (bytes `4cb93e`). `0x4fe53c` has two references,
  both here.
- **Port:**
  - **Size check:** 721 is 26 lines with explicit `\n`, the longest 82 characters (corpus). `wrapText`
    honours `\n` (`ui/font_atlas.cpp`), but `ConfirmModal`'s panel is 360 px wide, so most lines wrap
    again: roughly 35–40 lines at the menu font's 10 px pitch, near the full 480 px height. Capture 46
    shows the original's box wider and nearly screen-high. Port site: give `ConfirmModal` an optional
    panel width (about 560 px), so the text keeps its own line breaks. 399, 681 and 220 fit the default
    360 px boxes.
  - `ConfirmModal(text721)`, default labels "No"/"Yes", left/right: capture 46 shows No left and Yes right
    (oracle capture). Wood style through `setStyle`.
  - On dismiss with `!confirmed()`: `ctx.prefs->hideWPInstructions = true; ctx.prefs->save(ctx.prefsPath)`.
  - New `Prefs` field `hideWPInstructions` (default false), key `hideWPInstructions`, read with `readBool`
    and written in `save` (`shell/prefs.*`).
  - The once-per-run flag lives on the process, for example `AppContext`. A static would also do; it is not
    saved.
  - Escape or N on ConfirmModal also means No, so it writes the pref. The original MB_YESNO has no
    Escape. This is a port-side choice.

### 5.2 "Is your weapon purchase complete?", string 399 (bytes `4cb9d4..4cb9f3`)

- Campaign only (`[0x4fe538] == 0`): `0047bff0(hwnd, s399, caption 0, MB_YESNO)` → `ui_MsgBoxCreate`.
  Anything but 7 continues.
- No AI path: see headline 7.
- Port: `ConfirmModal("Is your weapon purchase complete?")`. Yes runs §6.1's campaign exit; No closes the
  box.

### 5.3 Dismiss: no confirm (bytes `4cbe56..4cbe96`)

### 5.4 Refusals

- **681** (purchase mid-battle, `005e12ac`): "General, you can't give the boys new guns\nwhilst they are
  still shootin' the old ones !\nWait til the dust settles\nbefore you upgrade the army's weapons."
- **220** (funds, `005e0e20`): "Purchase it with what? You have squandered your money!"
- Both are `0047bff0(hwnd, s, 0, 0)` (MB_OK, empty caption), with no SFX and no flash (decomp `004cf560`).
- Port: `ctx.screens->showNotice(ctx, text)`. The same call works from the overlay, as `openLoadShell`'s
  notices do.

## 6. Entry and exit wiring

### 6.1 What done does (bytes `4cb9f9..4cba93`)

Common steps: clear `[0x4f2908]`, flash, then `[0x5054f0] = 1` (paint off). Then:

| Case | Original | Port |
|---|---|---|
| Campaign (`4fe538 == 0`), 399 Yes | `loader_ReloadRosterDatabase(&g_NextBattleName)` `004aa7d0`, which ends in 0x3e2 | the reload and stage half of today's `continueAfterHospitalReport` |
| From the tent (`4fe538 = 1`, `4fe46c = 1`) | clear both flags, `state_ChangePhase(0x3d2)`, which recreates the tent | `pendingOverlay_ = kOpenTent` |
| From Ctrl-W (`4fe46c == 0`) | clear `4fe538`. If `[0x4fe460]` (a game in progress): `audio_StopSpeech` `004b0d20`, then `004ddd40` → phase 0x3a0/0x3a1 and redraw the panels. With no game in progress the window is left with paint off, unreachable from the battle menu. | `pendingOverlay_ = kClose` (the port has no speech channel) |

### 6.2 The entries

- **Tent hotspot** (`ui_CommandTentIdleHandler` `004caeb0` case 0x69, decomp):
  - `[0x4fe46c] = 1`, `[0x4fe538] = 1`, then `state_ChangePhase(0x3da)`, with no gate.
  - Port: `command_tent_screen.cpp` `route(kArmory)` stops showing `armoryNotice()` and calls a new
    `setOnArmory` callback. `BattleScreen::openCommandTent` sets it to `pendingOverlay_ = kOpenArmory` (new
    `OverlayTransition`), and the Armory returns to `kOpenTent`, the same shape as `openCasualtyReport`'s
    `returnTo`.
  - Delete `armoryNotice()` and its test.
- **Ctrl-W `0x9cd8`** (`state_ProcessMenuCommand` `004d03b0`, bytes `4d22e4..4d233c`):
  - Gate: `g_EditorMode == 0` and `FUN_00486980(1)`. That refuses when `g_NetPlayerCount == 1` and
    `g_CampaignSideFlag != g_CurrentPlayer` (the AI's half). Then `004869b0` refuses under autoplay or
    net, with SFX 0x41b, which is a dead row and so silent (av.md).
  - Then: log "PM goto ct", save the menu-bar state, hide the menu bar (`004d2d10(0, −1)`),
    `[0x4fe538] = 1`, `state_ChangePhase(0x3da)`.
  - Port:
    - add `menu_cmd::kWeaponPurchase = 0x9cd8` to `ui/menu_bar.h`;
    - add it to the wired list near `battle_screen.cpp`'s `menuBar_.setEnabled(cmd, true)` loop;
    - in `dispatchMenuCommand`: `if (!aiControlsCurrentSide()) openArmory(ctx, OverlayTransition::kClose);`
      with no notice;
    - the menu bar hides as for the other menu-opened overlays.
- **Between battles** (`00401000` cmd 3 with `[0x4fe538] == 0`, decomp):
  - SFX 3, growth `004aab80`, `[0x4fe538] = 0`, `state_ChangePhase(0x3da)`.
  - Port: split `continueAfterHospitalReport` (`shell/campaign_flow.cpp`):
    1. Hospital done: `growEndedBattle`, then `ctx.screens->requestPhase(GamePhase::Armory)`.
    2. A new `leaveArmory(ctx)` (any name): the current `stageBattle(… loadNextCampaignBattle …)` and its
       abandon-on-failure, called from the Armory's 399 Yes.
  - Callers to update: `tests/campaign_flow_test.cpp` (6 calls), `tests/campaign_select_test.cpp:565`,
    `hospital_report_screen.cpp:110`.
  - `headless_battle.cpp` runs growth and the reload itself (line 108) and never enters the screen.
    Unchanged; this matches the original, which needs a human at 399.
- **GamePhase:**
  - add `Armory` (0x3da) to `shell/game_phase.h`;
  - a `main.cpp` factory case (campaign mode, `ctx.campaign` required);
  - `phaseMusic` (§7).
- **The overlay:** the mid-battle instance is a `BattleScreen` overlay, not a phase, like `ReportScreen`
  `kMidBattle`. `phase()` returns `Battle` there, as `ReportScreen` does.

### 6.3 What mid-battle changes (decomp)

- Purchase gives 681.
- The Dismiss gates are false: SFX 4, no Dismiss sprites, help blank, hand cursor.
- No 399 prompt.
- The tips still show once per run.

### 6.4 Ticks for the overlay

`BattleScreen::update` returns at once while `overlay_` is set (`battle_screen.cpp`, `if (overlay_ ||
!camera_) return;`). The stepper's 200 ms repeat and the flash need time.

Port: have `BattleScreen::update` forward to `overlay_->update(ctx, dt)` before it returns. This is a small,
general change; the existing overlays' `update` is a no-op. No existing shell screen has a press-flash
timer (searched `shell/screens`, `ui/`); the Armory's own `update` would hold one.

## 7. Speech, SFX and music

- **SFX:** rows 3 and 4 only (§3.2). No speech starts. `audio_StopSpeech` runs only on Ctrl-W done
  (bytes, every audio call in `4cb4c0..4cfacf`).
- **Music** (decomp `0043cce0`): entering 0x3da plays id 13, MUSIC.TXT "Weapon Purchase" = four tunes,
  Intmusic, Batlcry, Johny, Intmusic (corpus).
  - `audio_PlayMusicId` `004aff50` picks one with the shared round-robin counter `[0x4fbb20]` (decomp). The
    port's `MusicPlayer::playList` with its per-list index is the judged divergence already recorded in
    `music_player.h`.
  - `musicFileForId(13)` returns nullptr.
  - Port: between battles, the Armory's `enter()` calls `ctx.music->playList({INTMUSIC, BATLCRY, JOHNY,
    INTMUSIC})` (with the "No Music" gate). `phaseMusic` keeps returning nullptr for Armory, since it
    returns one file.
  - Mid-battle (ruling candidate R3): the original switches to id 13 and back to battle music on return
    (0x3a0/0x3a1 play 0xe/0x13). The port's mid-battle overlays change no music (D3, #185). Default: keep
    the overlay silent like its siblings, and fold the Armory into whatever #185 decides.

## Port sites, summary

| Fact | Site |
|---|---|
| Screen, click table, commands, help table, cursor filter, flash | new `shell/screens/armory_screen.{h,cpp}` |
| Stepper (kind 3, compact) | new; small, `ui/` or inside the screen |
| Tips pref | `shell/prefs.{h,cpp}` (new field) |
| Tips, 399 | `shell/confirm_modal.{h,cpp}` (reuse; add an optional panel width for 721, §5.1) |
| 681, 220 | `ScreenManager::showNotice` (reuse) |
| Tent route | `shell/screens/command_tent_screen.*` (callback replaces `armoryNotice()`) |
| Ctrl-W | `ui/menu_bar.h` (`menu_cmd`), `battle_screen.cpp` (dispatch, enable list, `openArmory`, `OverlayTransition::kOpenArmory`, overlay update forward) |
| Between battles | `shell/campaign_flow.{h,cpp}` (split), `shell/game_phase.h` (`Armory`), `main.cpp` (factory), tests listed in §6.2 |
| Dismiss | org-keyed `selectAndReplaceLeader` (logic pins) |

## Facts that change the sizing doc

- Click table: 27 live rows, not 30.
- The "list widgets" are compact kind-3 steppers. The reuse table's `ui/listbox`/`ui/scrollbar` row does
  not hold: the stepper is new.
- `004ceb10` is the brigade panel's other view (toggle `0xb`); the leader ratings are `004cd950` (toggles
  `0x1e..0x20`).
- There are 42 cursor areas besides the 45 help areas, and a cursor filter `004cb520`.
- The tips modal's caption is "", style MB_YESNO. The INI is `%WINDIR%\civilwar.ini` `[main]`, read at
  startup only if the file exists.
- `004c4860` sets the window title with Army Supply (not ported; D1).
- Prompt 399 does not go through `00483e50` (#208).
- Overlays need an `update` forward.
- `ConfirmModal` needs a wider option for the 26-line tips text (721).
- #207 item 2 (the 100-row reset) cannot matter: no row carries a dismissed flag into an Armory open (§2.3).

## Ruling candidates (for Andy)

- **R1.** The division bar is not reset on a corps change (§2.3). Default: faithful.
- **R2.** Dismiss with an org of −1 reads before the delta table (§3.2). Default: guard as gate false.
- **R3.** Music while the Armory is open mid-battle (§7). Default: no change, follow #185.
- **Keyboard:** the original has none. The port's report screens map Enter, Escape and Space to done
  (`hospital_report_screen.cpp`, `report_screen.cpp`). Default: Escape (and Enter, Space) = the done
  button, which goes through prompt 399 between battles.

## Oracle asks

One, low priority. The port can ship on its default.
- **A1. Does the selection follow a held scroller arrow, or catch up after release?** The bytes fix the
  gate: the cascade runs only on `WM_NCHITTEST` (§1). Whether `WM_NCHITTEST` arrives during `SetCapture` is
  Win32/Wine delivery behaviour, recalled, not read from bytes.
  - Test: in the Armory, hold the brigade down-arrow on a division with three or more brigades, and watch
    whether the brigade portrait changes while the button is held.
  - Default: the selection catches up after release (the §1 port rule).
  - Tried first: the `00447d60`/`44f840` bytes, `00447eb0`, `main_IdleTick`.

## Issue drafts (outside the Armory PR)

- **D1. The window title never shows the phase's status line (`004c4860`).** The original rewrites the OS
  window title on each phase change and each purchase: "Civil War Generals II %s Army Supply = %d" in the
  Armory, and the time and supply in battle. The port's window title is fixed.
- **D2. Menu hover cursor tint: id 10 is frame 9, not 1.** The main menu's cursor areas use cursor id 10,
  and `input_LoadCursors` maps it to MOUSE02 frame 9 (a dark sabre). `main_menu_screen.h` uses frame 1 and
  notes the tint as unverified. `cursor_frames.py` shows the frames.

(#193 already covers Ctrl-H.)

## Size of this part

- **About 33 `pc_weap.c` functions** (structure, input, cascade, gates), the kind-3 widget (about 10
  `ui.c` functions), and the help, cursor, modal and entry sites.
- **Logic:**
  - the cascade (3 functions);
  - the filter toggle;
  - the stepper (part hit-test, 200 ms step, drag formula);
  - 12 command cases;
  - the cursor filter;
  - the `004cf890` swaps;
  - the tips pref.

  About 250–350 lines of port code.
- **Layout and data:** 27 click rects, 45 help areas with 33 strings, 42 cursor areas, 3 stepper rects
  and about 12 sprite cuts. About 150 lines of tables.
- **Wiring:** 6 existing files plus tests.
