# Stage 42 plan: campaign PR 3, the Armory

Andy, 2026-12-04: full campaigns, including the Armory. This is PR 3. PR 1 (#188), PR 2 (#204) and PR 2b (#209) are
merged.

Process of record: `CLAUDE.md`. Pins live in `re/export/stage42-evidence/` and are cited by section:
- `pins-armory-logic.md` ("AL");
- `pins-armory-screen.md` ("AS");
- `pins-armory-paint.md` ("AP").

Background: `re/export/stage39-evidence/pins-armory-size.md` ("SZ"). Its corrections are in AL §17, AS "Facts that
change the sizing doc" and AP §0. Where SZ disagrees with them, the pins win.

## Scope

In:
- **The Armory screen (phase 0x3da), between battles.** It has:
  - the three chain-of-command pickers and their cascade;
  - the weapon-card grid, with its filters and pages;
  - the price panels;
  - leader slots with a ratings toggle, and dismissal;
  - the brigade's compact and expanded stat block;
  - the help bar, the cursor areas, the tips modal and prompts 399, 681 and 220;
  - SFX and music.
- **Logic:**
  - stock (`004ae460`), the org lists, the cards;
  - trade-in and full-supply cost;
  - a purchase (`004cf560`);
  - dismissal (`00462e60(org,-1)`).
- **The mid-battle, view-only Armory,** opened from the Command Tent (replacing `armoryNotice()`) and from Ctrl-W
  (`0x9cd8`).
- **The money** (Andy, "both"):
  - `00494750`'s weapon arm at the four live combat sites (AL §1.2);
  - `00430da0`'s battle-end tail (AL §1.3): the early-finish ×1.25/×0.75 scaling, then each side's leftover supply
    pool. As a result, the endgame report's "Weapon Cost Captured" row stops reading 0.
- **The fight flags** (`004ae240`, #207 item 1), rebuilt at every battle build (AL §7).
- **The availability year index** is the current turn's year (`004704a0`; AL §3, §13).
- **Deviation 23** (#216; Andy, 2026-12-05): an artillery card's "AP" shows Power (`+0x5c`), like every other screen, and
  Hand-to-Hand stays out of sight (AP §3.2, "Open ruling").

Out:
- **Captured supply,** `00494750`'s supply arm (#210). It changes battle play.
- **The early-finish direction test** (#211). The tail uses the same `EarlyFinish` as `gradeBattle`.
- **Filed separately:** #212 (state.md), #213 (window title), #214 (menu cursor), #215 (fonts.md).
- **Phase 0x3d9:** dead; not ported (SZ).
- **No save version bump.** The original cannot save in 0x3d2..0x3e4 (AL §1.4). Between battles the money lives on
  the parked `EndedBattle`, and purchases and dismissals live in `run.army`, which the existing save already
  writes. Mid-battle money is already saved as `weapons_captured`.

## Rulings and choices

1. **Deviation 23, Andy.** In the card stat box with Range > 1, line 2 reads `"AP"` with `+0x5c` Power. Put a
   `DEVIATION (#216)` comment at the site and add a row to `re/notes/deviations.md`.
2. **Defaults the screen pins proposed; Andy did not object:**
   - R1: a corps change does not reset the division picker's thumb (faithful).
   - R2: Dismiss with an empty list (org −1) is refused, with SFX 4.
   - R3: music while the Armory is open mid-battle follows #185 (no change today).
   - Keyboard: Escape, Enter and Space act as the done button. Between battles that goes through prompt 399.
   - A1: the selection catches up after a held arrow is released (AS §1, the port rule).
3. **Dismissal runs on the parked state (coordinator).** The original dismisses on its one set of tables. At that
   point they are post-growth, and the ended battle's units are still present (AL §6.2). In the port:
   - The hospital pass, including promotions, already ran on `EndedBattle::state`.
   - Growth's only leader writes are u6/u7/u8 (`campaign_growth.cpp`).
   - So `growEndedBattle` also mirrors each grown leader's u6..u8 into `ended.state.leaders`.
   - A dismissal is then `fillOrgCommand(ended.state, org, ended.rng, /*writeF18=*/false)` followed by
     `foldBattleIntoArmy(run.army, ended.state)`. The fold writes only the posts that differ from the build, plus
     whole leaders (now identical to growth's) and the mints.
   - The tiers read none of u6..u8 or the orgs' growth fields (AL §6.2), so the chain sees the original's inputs.
   - Tests:
     - The one that discriminates: after growth and the mirror, `foldBattleIntoArmy` with no dismissal leaves
       `run.army` byte-identical. It catches any growth write the mirror misses.
     - A dismissal after growth keeps growth's u6..u8.
     - `InterludeReport::leaderDeltas` grows when a dismissal mints, because the ratings box indexes it by leader
       row.
4. **Money between battles** is `run.endedBattle->state.losses.weaponCostCaptured[run.side]` (AL §1.4). A purchase
   writes it there. The reload zeroes nothing in the army for it: the next battle starts at its own zero.
5. **The stock's year** is `yearIndexAtTurn(g_CurrentTurn)` (AL §3).
   - Between battles that is the turn the battle ended on.
   - `BattleScreen::endedBattle()` (the headless path goes through it) captures it from `model_.state.turn` onto a
     new `EndedBattle::yearIndex`, because by then `run.currentStem` is the next battle.
   - Mid-battle it is the current turn.
6. **A purchase stores the weapon id only** (`OrgRecord` f4, AL §5.3). Stage 40's reload carries it with no new code.
7. **One org input type, `std::vector<OrgRecord>`.**
   - Between battles it is `run.army.orgs`, whose f24 marks are rebuilt at every campaign battle build.
   - Mid-battle, campaign or standalone alike, it is the battle's `model_.set.roster.orgs`, a copy whose f24 the
     screen recomputes from the battle's units when it opens (`004ae240`'s marks, plus the orgs of removed units for
     `0046c670`; AL §7).
   - Purchases are refused mid-battle, so that copy is never written back.
   - The rules take the orgs, the leaders as `BattleState`, the unit types, the weapons, the side and the year. They
     never take `CampaignRun`; dismissal is the exception, and takes `CampaignRun&`.
8. **The battle-end settle runs once per battle,** behind a guard like `campaignRecorded_`.
   `openResultScreen` has four callers and a reopen path.

## Seam (coordinator, one commit before the lanes)

Shared declarations, so the lanes can work in parallel. Each lane fills in its own part:
- `CompactWeapon` gains `bulletCost` (+0x6c), `cost` (+0x70) and `avail[5]` (+0x78..), and `compactWeapons` loads
  them (AL §2).
- `EndedBattle::yearIndex` (ruling 5), set in `BattleScreen::endedBattle()`.
- `rules/armory.h` declares the logic API: stock, lists, cards, `tradeIn`, `fullSupplyCost`, purchase with its result
  code, dismissal and its gate. `rules/armory.cpp` holds stubs.
- `shell/screens/armory_view.h` holds the UI state the painter reads:
  - the selected corps, division and brigade;
  - the page, the filter and the selected card;
  - the three slot toggles and the brigade-panel toggle;
  - the pressed control and the flash phase;
  - mid-battle or between battles.
  It also declares the paint entry the screen calls.

## Lanes

Each lane has its own worktree off the seam commit, and its own build.

### Lane A: Armory logic (`rules/armory.*`, `gamedata/turn_schedule.*`, `rules/leader_replacement.*`, `rules/campaign_writeback.*`, `rules/campaign_growth.cpp`, `rules/campaign_army.cpp`, `rules/campaign_run.cpp`)

Every `rebuildFightFlags` call site stays inside `rules/`: the seed, the reload and the restore entry points.
`shell/campaign_flow.cpp` belongs to lane C.

- **A1. `yearIndexAtTurn`** in `gamedata/turn_schedule.*` (AL §3, §13). The test: STONES1..5 across Dec 31 1862.
- **A2. `rebuildFightFlags`** (`004ae240`, AL §7). Amended during lane A: it runs at the start of
  `closeEndedBattle`, before `writeBackUnits`, over every unit slot of the ended battle at its scenario level. No
  build entry into `rules/` has the scenario level. Army f24 has no reader between a battle's build and its close,
  and a restored battle also closes there, so the Armory sees the original's zero → marks → write-back → OR. The
  mid-battle screen computes the marks from the battle's own units (ruling 7).
- **A3. The rules,** filling the seam's stubs:
  - stock (`004ae460`, `ceilAwaySlack`, K = 0.01);
  - the corps, division and brigade lists (`004ae6f0/790/830`) and the cascade's selection rules (AS §2.3);
  - the cards and filters (`004cde90`, `004ce1f0`; modes 1–4 = classes 1/5/3/7);
  - `tradeIn` and `fullSupplyCost` (`004ae690`, `004ae650`);
  - the purchase (`004cf560`): the refusals 220 and 681, stock old++ and new--, the money, org f4.

  Test against capture 47 through BULL1's files, using the values `armory_stock_check.py` reproduces: all 12
  "Avail:" counts, trade-in −188518 and full supply 14883.
- **A4. Dismissal** (AL §6, ruling 3):
  - the `writeF18` switch on `fillOrgCommand`, threaded through the chain's apply (`00463600`) and the tier-2 refill
    recursion;
  - the gate: mid-battle, or `OrgDelta::dismissed` already set, refuses;
  - the mirror in `growEndedBattle`;
  - `OrgDelta::dismissed` set on a dismissal;
  - the re-fold.

  Tests:
  - the incumbent is never re-picked (AL §6.2's four reasons);
  - a mint draws `roll(0,19)` from the ended battle's Rng;
  - growth's u6..u8 survive.

### Lane B: the money (`rules/combat.cpp`, `rules/retreat.cpp`, `rules/melee_resolution.cpp`, `rules/turn.*`, one call in `battle_screen.cpp`, `headless_battle.cpp` if its end path bypasses it, `report_screen.cpp` comment)

- **B1. `captureWeaponCost`** (`00494750`'s weapon arm, AL §1.2). It runs at the four live sites.
  - Each site must use the men before removal, because the port zeroes a trapped unit early.
  - Mode 4 is cost × men lost; the mode-2/3 sites use men/2 or men/8.
  - It reads the Weapon Cost column (col 10, +0x70) from the `weapons` SpreadTable row `unit.weaponIdx`, which the
    combat functions already take. There is no new `BattleUnit` field and no `CompactWeapon` in combat code.
  - Credit the capturing side as the bytes do.
- **B2. `settleCapturedWeapons`** (`00430da0`'s tail, AL §1.3):
  - on an early finish, scale the pair ×1.25/×0.75 with `roundHalfAway`;
  - then add each side's leftover `supplyPool`.

  It is called once per battle, beside `gradeBattle`/`openResultScreen`, using the same `EarlyFinish`. The headless
  campaign path must settle too.
  - Update `report_screen_test`'s "honest zero" inputs to non-zero pairs, and drop the "unwritten" comment.

### Lane C: Armory screen structure, input and wiring (`shell/screens/armory_screen.*`, `ui/` stepper, `shell/confirm_modal.*`, `shell/prefs.*`, `shell/campaign_flow.*`, `shell/game_phase.h`, `main.cpp`, `command_tent_screen.*`, `ui/menu_bar.h`, `battle_screen.*`)

- **C1. The compact kind-3 stepper** (AS §2.1–2.2): 9×52, thumb sprite 18, 200 ms repeat, the trough does
  nothing, and the drag formula. It is small and owned by the screen, unless `ui/` already has a fitting home.
- **C2. `ArmoryScreen`:**
  - the 27-row click table and every command (AS §3), calling lane A's API;
  - the cascade on each mouse event while no stepper is held (AS §2.3);
  - the 45 help areas with the `004cf890` swaps (AS §4.1);
  - the cursor areas and the cursor filter (AS §4.2);
  - the tips modal with `hideWPInstructions` in prefs, and a wider `ConfirmModal` option (AS §5.1);
  - 399, 681 and 220 (AS §5);
  - SFX 3 and 4 and the 60+60 ms flash timing;
  - the keyboard defaults;
  - the mid-battle differences (AS §6.3).

  Tests: commands, gates and the cascade, driven by events.
- **C3. Entries** (AS §6):
  - `GamePhase::Armory` and its `main.cpp` factory, with the music list (AS §7);
  - `continueAfterHospitalReport` split into growth → Armory, plus `leaveArmory` = stage the next battle, with
    callers and tests updated;
  - the tent's `onArmory` callback replacing `armoryNotice()`;
  - Ctrl-W `kWeaponPurchase`, behind `!aiControlsCurrentSide()`;
  - `BattleScreen`'s `kOpenArmory`, and forwarding `update` to the overlay.

### Lane D: Armory painting (`shell/screens/armory_paint.*`, `shell/screens/battle_hud.*` hoists, `render/` font clip, art loaders)

- **D1. Hoists and new pieces** (AP "Port sites"):
  - hoist `drawPanelNumber`, `drawTextRightAligned`, `stampVerticalBar`, `strengthBarValue` and the art constants
    out of `battle_hud.cpp`'s anonymous namespace;
  - new: `FontAtlas::drawTextPreserveClipped` (`004d5760`);
  - the digit strips at 0x124 and 0x16d;
  - the WEAP_BIG and WEAPPART tables, and the MOUSE01 done-button cut.
- **D2. The painter,** one function per AP section, in `004cc100`'s order:
  - cards and the stat box, with deviation 23;
  - the price panels, filters and arrows;
  - the leader slots, ratings box and sabres (`armorySabreValue`);
  - the compact strip and expanded block. Mind the "traps" where a battle-HUD reuse differs (AP "Port sites").
  - list thumbs and the press flash.

  Reuse the battle HUD's figurine, meter, portrait and font specs.
- **D3. Render tests** against capture 47 (and one fixture from capture 46), as planned in AP §10.

## Order

1. Seam (coordinator).
2. Lanes A, B, C and D in parallel.
3. One reviewer per lane, for fidelity and quality. One fix round each.
4. Integration on `stage42-armory`, in this merge order: B (small), A, D, C. C last, because it wires everything;
   `battle_screen.cpp` is shared with B and the coordinator resolves any conflict.
5. Headless sweep. The campaign path never enters the screen (a human is needed at 399), so the sweep checks the
   money and the fight flags across the corpus.
6. Whole-stage fidelity audit.
7. Run the CI annotations steps locally, then ask Andy before pushing or opening the PR.

## Evidence and mutation checks

Each lane writes `re/export/stage42-evidence/mutate_s42<lane>.py` plus its log: a handful of mutations of the gates
it introduces, run by the script in parallel. A generated header changes only through its generator.
