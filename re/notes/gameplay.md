# Gameplay lane — Stage 6 oracle capture (live session, 2026-07-10)

Ground truth for the order/combat/turn UI, captured live from the original
under Wine (`WINEPREFIX=~/.wine-cwg2-whq`), Andy at the keyboard. Same row
discipline as battlefield.md: layout/text/sequence facts only, never image
data; verbatim strings in double quotes; screenshots numbered `31-…` onward
in `re/oracle/` (gitignored). Non-uniform capture scale caveat applies to
every PNG (battlefield.md "Open items" correction) — calibrate within the
image, never assume 2×.

Scenario: BULL1, Confederate, unless a row says otherwise.

STATUS: SESSION COMPLETE (2026-07-10/11). Known not-observed items, all
explicitly assigned to RE tasks: rear-attack question wording (RE-prep B),
day→night flip presentation (RE-prep A), per-menu item lists (RE-prep C
extracts from PE MENU resources — live menus close on the screenshot
chord), "New"-abort confirm wording (RE-prep C), dig-in's exact stat
effects (RE-prep A/B), flee-START modal wording (RE-prep B).

MAJOR MECHANICS THIS SESSION SURFACED that no prior RE pass had:
formation system (incl. cavalry mount/dismount unification), per-side
supply-point pool + three resupply surfaces (rest order, dig-in order,
end-turn bulk modal), flee mode, leader mortal-wound replacement, per-turn
VP accrual, movement-range shading (= the MASK*.LBM family, retroactively
explaining a Stage 5 mystery), region-keyed 3-cursor model, full unit/
leader stat-panel layout, combat presentation sequence (sound → defender
anim → attacker anim → result modal; retreat-anim variant; click-through
skippable), endgame report + grading labels.

## 1. Move gesture (select → left-click destination)

- Reachable empty hex — sequence observed: NO preview/confirm of any kind —
  the move commits immediately on the left-click and the unit starts
  animating. No path line, no highlighted route, no second click.
- **MOVEMENT-RANGE SHADING (new mechanism, `31-move-range-shading.png`):**
  while a unit is selected, hexes it can REACH render normally and every
  other hex is darkened with a dither/stipple shade overlay (visible as the
  red/dark dot pattern across the unreachable ground in the capture). This
  RETROACTIVELY ANSWERS battlefield.md's open item "terrain stipple/dither
  patterns visible over open ground in several shots (e.g. 16/18) — map art
  or wine artifact?": neither — those captures simply had a unit selected,
  and the stipple IS the unreachable-hex shade. STRONG RE LEAD (Task 2):
  the `MASK0-4.LBM`/`HMASK*`/`NMASK*`/`NHMASK*` family (round-4 Item 3
  decoded MASK2/3/4 as "tessellated hex fire/damage-effect texture, dark
  red/orange/maroon, covering the whole sheet", use unknown) is almost
  certainly THIS overlay art — the "MASK" name finally makes sense
  (H=half-zoom, N=night variants, matching the tile-sheet family pattern).
  **RESOLVED (Stage 6 Task 2): hypothesis REFUTED.** Disassembly shows the
  shading is a Dijkstra flood-fill (`state_FloodFillMoveRange` `0045e520`)
  rendered via a MAPBITS.LBM tile, not the MASK*.LBM family (unitgfx.md's
  own Q3 section had already independently confirmed MASK/HMASK are
  terrain-only TerrFx overlay art, unrelated to units) — see
  `re/notes/orders.md` §3a for the full mechanism.
- Movement animation: hex-by-hex slide (not instant). When the unit walks
  off the visible edge, the camera IMMEDIATELY recenters on the unit
  mid-move, and recenters on it again when the move completes.
- MP feedback in panel: updates at the END of the move only, not per hex.
- UNreachable hex — rejection feedback: no visual change, but a VOICE LINE
  plays: "No, sir". (CORRECTED from the first pass — Andy initially
  reported nothing, then remembered the sound. The visual negative
  feedback is the shade overlay itself; audio is the active rejection.)
- Cursor: sword throughout the whole cycle (select, hover, during move).
- Shading recomputes live: after a partial move, the unshaded region
  shrinks to what the REMAINING MP reaches; a unit with no MP left shows
  everything shaded.

## 2. Attack gesture + combat presentation

- Attackable enemy, left-click — full sequence: (1) a SOUND plays first,
  unit-type-flavored (horses neighing when the attacker is cavalry);
  (2) a combat ANIMATION of the DEFENDER unit plays; (3) then an animation
  of the ATTACKER (Andy: "saw some infantry dudes when I attacked, then
  saw horses"); (4) then the battle-result MODAL. Each animation is
  click-through skippable. Animations draw in the center of the screen,
  roughly 1/3 screen width and height (not capturable mid-play; size/pos
  from Andy's estimate).
- Artillery attacker with no defensive fire: only ONE animation (the
  attacker's) — the defender animation is skipped entirely.
- **Battle-result modal** (`33-combat-result-modal.png`): wood-styled
  dialog, two columns "Attacker" / "Defender", four rows:
  "Firepower" (−1 / 0), "Casualties" (0 / 1), "Morale/VPs" (1 / −1),
  "Supply" (0 / 0), gold OK button bottom-right. Values read as DELTAS
  from this attack, not absolutes (signed values both directions), except "Supply",
  which is the supply each role captured this attack and never negative (Stage 43,
  `0048fb20`'s `[0x6026cc]`/`[0x6026d0]`).
  NOTE the row label "Morale/VPs" — morale change and VP score are one
  coupled quantity in the report (victory-grading lead for RE-prep C).
- **Retreat notice** (`34-retreat-given-ground-modal.png`): when the
  defender must retreat, a modal appears BEFORE the attack animations:
  "Sir, the defender's men have given up their ground." — i.e. resolution
  math runs first, presentation follows (matches the CR_* pipeline
  ordering: retreat resolution is a late step but display happens after
  the whole sequence resolves).
- Out-of-range attack (`32-attack-out-of-range-modal.png`): wood modal —
  "Sir, there is no chance of attacking that enemy. Time is too short,
  they are too far away, and the countryside is unforgiving." + OK.
  (So attack rejection is a MODAL, unlike move rejection's voice line.)
- **Panel figurines update live** (`35-panel-figurines-condition-update.png`):
  as a unit takes casualties/morale damage, its figurine cards in the
  bottom panel change state (capture shows R. Boone / Boone's
  Sharpshooters: boot 15, ammo 0, strength badge 37, with figurines in
  visibly degraded poses — one slumped/wounded). Live confirmation of the
  4-tier condition bucketing pinned in battlefield.md (fields u7/u8/u9 +
  "4th dude"); the tiers move DURING battle as stats move.
- Rear-attack question: not yet observed this session.
- **Leader casualties in combat** (`54-leader-mortal-wound-modal.png`,
  `55-combat-result-leaders-killed-row.png`): when the leader-death roll
  hits, a modal appears DURING the battle-animation phase: "The defending
  general received mortal wound, and has been replaced by his
  second-in-command." — note the pinned effect: REPLACEMENT by
  second-in-command (RE-prep A/B: replacement source = org chain / .LDR
  commandId?). The battle-result modal then carries an EXTRA row below a
  blank line: "Leaders Killed" (0/1). That capture also shows the delta
  scale on a leader-death combat: Firepower 0/−7, Casualties 0/34,
  "Morale/VPs" 37/−28 — leader death swings morale/VP massively.

## 3. Cursor inventory (hover states)

THREE shapes total, region-keyed, NOT target-keyed:
- Anywhere on the main map = SWORD (own unit, enemy in or out of range,
  empty hexes — no attack-affordance cursor change at all).
- Anywhere on the lower panel/bar = GLOVE (the hand).
- Over the minimap = generic mouse pointer (arrow).
No other shapes observed. (Settles the Stage 5 cursor residual: the
region→shape mapping is the whole story; frames 0/1 hand/sword reading was
right, plus a plain arrow for the minimap window.)

## 4. Order buttons (with a unit selected)

- **"Dig in and resupply"**: plays a dig sound, ENDS the unit's movement
  (MP→0), shovel marker appears at the upper right of the hex immediately,
  and "ups the stats" (which stats exactly = RE-prep; supply/org
  candidates). Clears/greys the undo button. (Stage 54: it opens the same resupply
  ladder as Rest whenever the unit's supply is below Full Supply + 2; orders.md "Stage 54".)
- **"Rest and resupply"**: opens a wood modal (`36-resupply-modal.png`):
  "Supply Points Available = 2105" / "Enter amount to resupply:" with
  radio choices "Over Supply - Full Supply required", "Full Supply - 157",
  "Half Supply - 0", "Qrtr Supply - 0", "No Supply - 0", OK. Also ends the
  unit's movement and buffs stats. Clears/greys undo. **NEW MECHANIC for
  the rules layer: a PER-SIDE SUPPLY-POINT POOL (2105 here) that resupply
  draws from, with a per-unit full-supply cost (157 for this unit); the
  0s on lower tiers need RE (cost display rule unclear from one sample).**
- **"Change formation"**: toggles the unit between two formations with
  distinct on-map art — `37-formation-line.png` (spread line) ↔
  `38-formation-march.png` (march column, angled muskets) — costing MP
  each toggle. Observed on an infantry starting in march formation:
  MP 13 → 10 → 6 → 0 across three toggles (raw sequence; cost rule = RE:
  not constant — 3/4/6 — possibly fraction-of-remaining or
  formation-direction-dependent). Undoable (see §5). **MAJOR SPRITE-LANE
  IMPLICATION: this is almost certainly the sprite cellIndex's 2-way
  `state` dimension (unitgfx.md). Stage 5 Task 9 pinned `state =
  (occCount==2)` from `004dce70`'s placement branch — that reading is now
  SUSPECT/incomplete (formation is the live driver of the art swap);
  RE-prep A must re-read `004dce70` and the formation-order writer
  together.** Also affects movement economy (march formation presumably
  cheaper per hex — RE the MP-cost coupling) and plausibly combat inputs.
- **Hotkeys observed**: F = change formation, R = rest/resupply, Z = zoom.
- **TurnDisplay group**: flag = no observable effect this session; zoom =
  toggles full↔half zoom live (`39-fullzoom-view.png` /
  `40-halfzoom-view.png` — half zoom is fully functional in the original:
  smaller sprites, wider viewport, outlines + labels + minimap unchanged);
  undo = §5; end-turn = §6.
- **"Go to the Command Tent"** (`43-command-tent.png`): a full-screen
  painted scene with HOTSPOT navigation (hover text names each target):
  leftmost mounted officer = "return to game"; officer on the white horse
  = "objectives report" → opens THE BRIEFING SCREEN mid-battle
  (`44-objectives-report-briefing.png` — same layout as Task 10.5's
  briefing: wood text panel + scroll arrow, gold title plate "Bull Run,
  Alt 1", both commander portraits, .OVW thumbnail, `done` button — the
  briefing screen is REUSED as the objectives report); the two mounted
  officers to his right = "casualty report" → `45-casualty-report.png`
  (funeral music plays on entry); the cannons at right = "weapons report"
  → first visit shows a tips modal (`46-armory-tips-modal.png`, "Welcome
  to the Armory, General." + full usage text + "(Show these tips again
  next time?)" No/Yes) then the ARMORY (`47-armory-weapons-report.png`).
- **CASUALTY REPORT (`45-casualty-report.png`) — the report-writer field
  list, LIVE:** sepia photo-montage backdrop, columns "Conf." / "Union",
  rows verbatim: "Men Killed" (24/2), "Men Wounded" (48/8), "Leaders
  Killed" (0/0), "Leaders Wounded" (0/0), "Men Deserted" (0/0), "Men
  Surrendered" (0/0), "Supply Captured" (404/0), "Weapon Cost Captured"
  (850/1262), "Value of Controlled Victory Hexes" (25/10), "Victory
  Points" (129/275); below: "Turn 5 of 48" and "Ending Time : 19:00 on
  July 22, 1861"; `done` button bottom-right. This pins the
  killed-vs-wounded split as EXPLICIT SEPARATE REPORT ROWS (combat.md's
  two per-side `__ftol` sub-totals), plus desertion/surrender tallies,
  captured supply/weapon-value accumulators, VP-hex value vs total VP as
  DISTINCT quantities (grading inputs for RE-prep C). Likely the same
  writer family as the after-action report (verify in RE-prep C).
- **ARMORY (`47-armory-weapons-report.png`):** weapon re-equip/purchase
  screen — grid of weapon cards (name, $ cost, "WP" weapon power, "HH"
  hit-hardness?, "Avail:" count, ammo-cost icons; current gun outlined
  red, chosen outlined white per the tips text), army-structure portrait
  chain bottom-left (Beauregard → Farnholme → Bonham + brigade figurine
  strip), pricing panels bottom-right ("$850" total supply points /
  "$188518" cost of selection (red) / "$14883" cost to fully supply).
  Andy's own read: mainly a campaign feature; whether mid-battle purchase
  affects the current battle is UNKNOWN — RE-prep C question. SCOPE
  DECISION PENDING for Stage 6 (see wrap-up).
- **Mount/dismount = "Change Formations" for cavalry, CONFIRMED** on two
  different cavalry units (`49/50-cav-*.png`, `51/52-cav2-*.png`): the
  toggle swaps mounted art ↔ dismounted (men on foot) art. MP cost is
  substantial and unit/state-dependent (first unit: 0 MP left after
  dismount; second: some MP left but fewer) — same non-constant cost
  pattern as the infantry 13→10→6→0 sequence. UNIFIES three pinned
  fragments: the sprite `state` dimension, the `+0x91` mounted-ish flag,
  and combat.md's `combat_FpCavDismountedAttack` (`004ca010`) variant +
  "unittype class==5 && +0xb0==1" mounted modifier — one formation
  system, class-flavored (infantry: line/march; cavalry:
  mounted/dismounted).
- **Panel/message-strip stat readout (`41/42-undo-*.png` incidental):** a
  text line "MP 13 SP 6 FP 1"-style (MP/SP/FP triplet) renders above the
  org-name line in the bottom-bar area for the selected unit. Not part of
  Stage 5's HUD pin — RE-prep A should locate the writer (message strip
  vs TurnDisplay slot) and pin the fields (MP = move points, SP = supply,
  FP = firepower estimate? — if so this is ANOTHER live surface of the
  §8 fire-estimate number).

## 5. Undo

- After a move: restores POSITION and MP both; the unit can then re-move
  its full distance. (`42-undo-active.png` shows the button active.)
- After an attack: attacks CANNOT be undone — the undo button renders
  shaded/greyed (`41-undo-shaded-after-attack.png`), click inert.
- Depth: SINGLE-LEVEL. Move unit A then unit B → undo reverts B only,
  then the button greys (nothing further). Formation changes are also
  undoable. "Dig in and resupply" and "Rest and resupply" CLEAR the undo
  stack (button greys).
- **ANDY PORT DIRECTIVE (deliberate deviation candidate): prefer
  FULL/multi-level undo, cleared on attacks (and presumably the other
  clearing orders), IF cheap to implement; if materially harder, keep the
  faithful single-level and file an issue for later.** Since the port owns
  its own order/undo stack, multi-level is likely cheap — decide at Task 8
  implementation, document either way.
- Retreat animations: a DISTINCT retreat animation plays (instead of the
  standard defender animation) when the defender retreats — including
  artillery-caused retreats.

## 6. End turn + handover

- **End-turn press → a BULK RESUPPLY modal first**
  (`48-endturn-resupply-modal-and-full-panel.png`): "Supply Points
  Available = 1371" / "Enter amount to resupply all units that did not
  move this turn" with the same Over/Full/Half/Qrtr/No radio ladder
  ("Full Supply - 200" here) + OK. Choose → OK → the turn hands over.
  So end-turn = (optional bulk resupply of unmoved units) THEN handover.
- **This session ran vs the AI** (BULL1 single-player default): after OK
  the UNION (AI) half plays out visibly — enemy units move and attack on
  screen; the camera recenters on and follows each moving enemy unit
  exactly as it follows friendly moves; attack animations play; every
  casualty report is a modal the human must click through mid-enemy-turn.
  NO "Union Commander: Prepare to issue orders." modal appears in AI
  mode — the prepare-modal seen in Stage 5's capture 12 is the BATTLE-OPEN
  modal (and presumably per-side in true hotseat; hotseat flow not
  observable in this AI session — port keeps the per-side prepare modal
  for its hotseat mode as the natural equivalent).
- Strip layout during the AI half: does NOT re-mirror; the active enemy
  unit's data shows on the ENEMY's side of the strip (both panels track
  their own side's active unit).
- Turn counter: stays "Turn X" through the Union half; increments to X+1
  when the Confederate half begins. (Confederate = first player in BULL1.)
- Day→night flip: not reached this session.
- **BONUS — FULL UNIT-PANEL STAT LAYOUT PINNED (`48-…png`, left half of
  the bottom bar, cavalry unit selected):** leader mini-panel at far left:
  "Infl 86 / Org 81 / Loyl 83 / Hlth 99" + rank line "Brigadier Gen" +
  org line "1st Corps"; unit panel: weapon card art + "12" + weapon name
  "Palmetto & Saber93"; stat block: "Org 99  Qual 81  Exp 64 / Hlth 99
  #Men 43 -> 43 / Mor 91  MP18  SP 8  FP 0"; terrain thumbnail (wooded
  road) at right. This is the REAL content of Stage 5's placeholder
  frames: the five-stat cluster (Org/Qual/Exp/Hlth/Mor) is displayed
  NUMERICALLY per unit, plus #Men current->? arrow pair, MP, SP (supply),
  FP (firepower estimate — 0 here matching an unengaged/leader-range
  context), and the leader's own Infl/Org/Loyl/Hlth quartet. The earlier
  "MP 13 SP 6 FP 1" line (§4) is this same stat block's bottom row.
  Buttons visible with text labels: `menu` (labeled!), flag plate, `undo`,
  `turn`.

## 7. Big-star probe

- With moved+attacked units on both sides (post-AI-half): NO oversized
  org star anywhere — map, panels, org displays. Consistent with Stage
  5's Round-6 verdict (trigger unknown, never fires in battle view);
  strengthens the close-as-unwired case unless RE-prep A finds the
  caller.
  **RESOLVED (Stage 6 Task 2): TRIGGER FOUND.** It fires only during a
  narrow leader-reassignment interaction (the `'C'` order tag,
  `input_ApplyLeaderAssignCommand`) — a UI mode this session's ordinary
  move/attack/select play never entered, which is exactly why the negative
  probe above never observed it despite the trigger being real and
  reachable. See `re/notes/orders.md` §7 and `battlefield.md`'s Round-6
  Item 1 correction note.

## 8. Fire-estimate calibration rows (panel FP number)

Observed live (infantry near the front, FP read off the stat block):
- Enemy ADJACENCY/DISTANCE: apparently IRRELEVANT — moving adjacent to an
  enemy did not change FP. (Tension with battlefield.md's reading of a
  `FUN_004664c0` terrain/distance factor "against the current/
  g_DefendingUnitNum unit's hex" — the factor may be about the unit's OWN
  hex terrain, or context-gated; RE-prep B must reconcile with this
  observation.)
- Formation change: FP DROPPED by 1 per toggle, repeatably.
- Moving out of a dug-in state: FP GAINED 1 (dug-in trades off the
  offensive estimate?).
- Attacking: decreased BOTH SP and FP (and morale and other stats).
So observed FP inputs: formation state, dug-in state, supply expenditure,
post-combat stat damage — NOT distance-to-enemy.

## 9. VP hexes

- Moving onto an enemy-owned VP hex: flag art flips IMMEDIATELY on
  occupation. No sound, no message.
- "Value of Controlled Victory Hexes" (casualty report) changes with
  ownership; **"Victory Points" ALSO changes turn to turn on its own** —
  per-turn accrual from held hexes or similar. Andy: "Presumably you'll
  have to find this logic" — RE-prep C owns the VP accrual formula.

## 10. Menu bar

- Top-level bar (`56-menubar-toplevel.png`): "File", "Game Controls",
  "Display", "Officer's Reports", "Reports", "Help" — with keyboard
  accelerator underlines (F/G/D/O/R/H). Windows-chrome-styled white bar.
- Individual menu ITEMS not capturable live (the screenshot chord closes
  the open menu). NOT A GAP: the full menu tree lives in Cwg2.exe's PE
  MENU resources — RE-prep C extracts labels, accelerators, and grey
  conditions from the binary directly (more exact than captures anyway).
- Reinforcements Report / mid-battle loss reports: reachable via the
  Officer's Reports / Reports menus — layouts per RE-prep C + the
  casualty report already captured (`45-casualty-report.png`).

## 6b. Reinforcement arrivals (observed)

- At turn start, AFTER the turn-number modal, one modal PER arriving
  formation (`53-reinforcement-arrival-modal.png`): "Bee's Brigade
  (2nd/2nd Division), Infantry has arrived." + OK.

## 11. Battle end

- **File menu contents** (read live, verbatim order): "New" | "Save Game",
  "Save As", "Load Saved Game" | "Options" | "Exit". Hitting "New" ABORTS
  the battle straight back to the main menu — NO ending screen, no
  after-action report on abort. (Confirm-modal wording, if any, not
  captured — the screenshot came back as the menubar; minor, RE-prep C
  can read the handler.)
- **Real battle end captured** (played BULL1 to a loss by ending every
  turn; Cmd-T observed as an end-turn accelerator): a full-screen ENDGAME
  REPORT over a painted backdrop with sad music
  (`59-endgame-report-major-defeat.png`, `60-…-stage2.png` — dismissed by
  two clicks, both captures show the same layout): headline **"The
  Confederacy has suffered a Major Defeat"** (grading label pinned),
  columns "Conf." / "Union", rows verbatim: "Men Killed" (104/26), "Men
  Wounded" (209/61), "Leaders Killed", "Leaders Wounded", "Men Deserted",
  "Men Surrendered" (all 0/0), "Supply Captured" (0/3019), "Weapon Cost
  Captured" (1041/26877), **"Victory Points from Victory Hexes"**
  (42/729), "Victory Points" (106/799). Then → main menu.
  NOTE the label difference vs the mid-battle casualty report:
  final = "Victory Points from Victory Hexes" (accrued), mid-battle =
  "Value of Controlled Victory Hexes" (current holding value) — two
  distinct quantities in the same row slot; RE-prep C pins both.
- Keyboard: ENTER works as OK on modals everywhere (port the same).

## 13. Flee mode (observed, unprompted)

- A badly beaten unit enters FLEE mode and starts RUNNING toward the map
  boundary on its own (visible as a distinct unit state; bottom-middle
  unit in the session's observation). A modal announces it
  (`57-flee-mode-modal.png`). When the fleeing unit REACHES the boundary
  it leaves the battle permanently, with modal
  (`58-flee-exit-modal.png`): "A brigade done run back to their farms,
  General. We'll not see them again for this battle." + OK.
  (Both captured modals render the same exit text — the flee-START
  modal's own wording may differ; re-verify wording in RE-prep B's morale
  lane, which owns the flee trigger/pathing/exit logic.)

## 14. Hotseat entry (original's flow)

- Hotseat = MULTI PLAYER main-menu button → Win32 "Select a Session"
  dialog (`61-multiplayer-session-dropdown.png`) with connection types:
  "Hotseat Game", "Email Game", "Sierra Internet Gaming System", "IPX/
  Modem/Serial Connection For DirectPlay" + Host/Join. Choosing Hotseat →
  Begin → the NORMAL battle/side-selection flow; nothing downstream
  visibly differs.
- **ANDY SCOPE RULING: hotseat ONLY — none of the other session types
  will ever be implemented.** Port shape: MULTI PLAYER → straight into
  the battle-select flow as a hotseat session (an in-engine picker for
  parity is unnecessary; the other modes don't exist). Until Stage 7's
  AI, the BATTLES path is also effectively hotseat.

## Scope rulings from this session (Andy, live)

- **Command Tent: IN Stage 6** — tent screen + hotspots: return,
  objectives report (reuses the briefing screen), casualty report (the
  report writer being ported anyway). **Armory: DEFERRED** — hotspot
  present but showing a not-implemented notice or greyed (mid-battle
  purchase semantics unknown; campaign-flavored feature).
- **Half-zoom: stays deferred** (zoom button inert with citation),
  per Stage 5's art gap — rendering feature, not gameplay.
- **Undo: prefer multi-level** (cleared by attacks/dig-in/rest), fall
  back to faithful single-level if materially harder (§5).

## 12. Stacking

- Third unit into a 2-stack: PREVENTED BY REACHABILITY, not by an error —
  once a hex holds two units, it renders SHADED (unreachable) in the
  selected third unit's movement-range overlay, so the move can't even be
  issued. No message/voice involved. (The "Too many units per hex" string
  `00405ff0` is a LOAD-time check, not the runtime gate — runtime
  stacking control lives in the reachability computation.)
