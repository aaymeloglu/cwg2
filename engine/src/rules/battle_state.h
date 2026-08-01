#pragma once

#include <array>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "gamedata/game_set.h"

namespace cwg2 {

// One placed/battle-live unit, mirroring the ROSTER record's live fields —
// NOT the on-board Cwg2UnitBattleRec (0xc8) the original plan's pre-dyntrace
// framing assumed. combat.md's "Dyntrace 2026-07-11" section proved the
// on-board struct is dead for combat resolution in a real battle: the DRL/
// combatrl.c engine reads/writes Cwg2UnitRosterRec (g_UnitDataTable, 0xf8)
// directly, at the offsets cited per field below. gamedata/roster.h's
// UnitRecord stays the immutable parse layer; this is rules/'s own mutable
// copy, built once by buildBattleState.
struct BattleUnit {
    // Back-reference into the ScenarioSet::roster.units this unit was built
    // from — display-only strings (name, org path) and the unit's own .UDT
    // id stay on the roster; rules/ never re-derives them (Task 6 reads both
    // BattleUnit and roster[rosterIndex] side by side).
    int rosterIndex = -1;

    // +0xb4 (udt.md field 19, already a typed UnitRecord::side column).
    // 0 = Confederate, 1 = Union.
    int side = 0;

    // The five-stat cluster, .UDT cols 7-11 -> roster +0x74/+0x78/+0x7c/
    // [+0x80 gap, confirmed NOT part of the cluster]/+0x84/+0x88 (combat.md
    // "Dyntrace 2026-07-11" roster live-field map, 43/43 or 42/43
    // dump-verified per column). WHICH of experience/quality/health/
    // organization/morale each column positionally is stays OPEN (udt.md) —
    // named stat7..stat11, not guessed semantic names, per the standing
    // "do not invent" rule until a future pass pins the order.
    int stat7 = 0;   // +0x74, .UDT col 7
    int stat8 = 0;   // +0x78, .UDT col 8
    int stat9 = 0;   // +0x7c, .UDT col 9
    int stat10 = 0;  // +0x84, .UDT col 10
    int stat11 = 0;  // +0x88, .UDT col 11

    // +0x8c (udt.md field 12, already a typed UnitRecord::hexId column):
    // column*100+row, 99999 = off-board. +0x90/+0x94 are just a cached
    // decode of this same value (col=hexId/100, row=hexId%100) — the port
    // decodes on demand rather than mirroring the redundant cache fields.
    int hexId = 0;

    // +0x9c: supply count (SP). combat.md's Dyntrace section upgrades this
    // from the previously-bare "+0x9c gate" (unit+0x9c==0 -> "Out of
    // supply") to a genuine small-integer count, initial value sourced from
    // .UDT col 14 (udt.md field 14/`u14`, "record +0x9c" — pinned Stage 6
    // Task 5 spec review, corpus-diff-verified 43/43 exact against the
    // dyntrace's pristine roster dump).
    int supply = 0;

    // +0xa0 (udt.md "movement points — resolved", already a typed
    // UnitRecord::movePoints column). Current MP pool, replenished from
    // UNITTYPE.TXT at every half-start (orders.md §5b).
    int mp = 0;

    // +0xb0 (orders.md §3b: unk_0x9c+0x14 == +0xb0), a 2-way boolean.
    // Direction pinned (combat.md attack-legality; input_HandleAttackClick
    // 00416c10:128-153 + FUN_00491760): formation 1 is the DEPLOYED/combat
    // state, 0 the MOBILE state -- for infantry 0 = march (column), 1 = line;
    // for cavalry 0 = dismounted, 1 = mounted. The attack path auto-changes a
    // non-cavalry attacker to formation 1 (line) before firing, and the
    // firepower math penalizes formation 0 for infantry (the *1/3 march
    // discount, combat.cpp firePowerCore) -- both consistent with 0 = march,
    // NOT 0 = line. (Cavalry is exempt from the auto-change: dismounted (0) is
    // already its fighting stance, so 1 = mounted carries the *0.8 fire scale.)
    // INITIAL value pinned Stage 7 Task 2: .UDT field 18 (roster.h's
    // UnitRecord::formation), corpus-diffed against
    // re/extracted/dyntrace-2026-07-11/roster.bin's pristine BULL1 turn-1
    // +0xb0 vector (43/43 exact), cross-verified against the loader's own
    // write site (00405ff0's field-18 case). buildBattleState now seeds this
    // from the scenario data instead of defaulting every unit to 0 -- the old
    // default silently poisoned turn-1 march-penalty MP math (this struct's
    // own gTerrFX 3-axis citation above) for any scenario shipping a
    // pre-deployed (formation-1) unit.
    int formation = 0;

    // +0xb8/+0xbc (udt.md's "Runtime offset note", combat.md's Dyntrace
    // section): the third-flip-settled pair. origMen is the static starting
    // strength (+0xb8, UnitRecord::origMen); men is the current, mutable
    // strength (+0xbc, UnitRecord::men) — men is what casualties decrement.
    int origMen = 0;
    int men = 0;

    // +0xd0 (combat.md "DRL data-plumbing hazard" + Dyntrace section,
    // dynamically confirmed: Boone's Sharpshooters 1->0 across a successful
    // attack). Sourced the same way Stage 5's map_renderer.cpp already
    // reads it for the shovel marker (kDugInFlagsField, raw field 26) — a
    // TENTATIVE column identification (evidence-grounded, not corpus-join
    // confirmed), reused here rather than re-guessed, per the project's DRY
    // directive.
    bool dugIn = false;

    // Persistent multi-turn "broke and is running for the map edge" state
    // (gameplay.md §13). combat.md's Task 3 pass searched for the storage
    // bit and came up BOUNDED DEAD END ("FLEE mode... persistent multi-turn
    // state not located"); Task 9b's own follow-up pass re-confirmed this
    // stays unresolved even after the live combat family was fully mapped
    // ("FLEE's own persistent multi-turn driver is NOT resolved by
    // combat_DrlResolveRetreatOrDestroy... FLEE REMAINS the bounded dead-end
    // this file's own 'FLEE mode' note already documents — not this combat
    // path"). Stage 6 Task 10 Commit C (flee/leader-replacement consequences)
    // therefore does NOT implement flee: no trigger, no autonomous per-turn
    // pathing, no exit condition — this field stays permanently false,
    // written by nothing, until a future RE pass finds the real driver
    // (state.md/PLAY06.C's own `state_StartSideHalf`/`state_EndSideHalf`
    // lane, per combat.md's own pointer). Leader replacement (this same
    // commit) IS implemented — see `rules/combat.h`'s own citations.
    bool fleeing = false;

    // "Has fired this half" (combat.md CR 0xf sets the ON-BOARD struct's
    // flags|=4; the roster side lives somewhere inside the +0xf0 status-flag
    // bitfield orders.md §5b's half-start reset clears in bulk
    // (`+0xf0 &= 0xffffd75e`) without isolating fired's own bit). Always
    // false at build time — every unit starts a fresh battle before any
    // half-start reset, which is exactly the reset's own postcondition for
    // this flag. Task 10 sets it on attack, Task 7's TurnController clears
    // it at half-start.
    bool fired = false;

    // "Moved (or attacked) this half" -- Task 8.5's own addition, no
    // dedicated BattleUnit mirror existed before this task needed one. The
    // end-turn bulk-resupply pass gates on exactly this condition
    // (combat.md's Dyntrace 2026-07-11 "End-turn bulk resupply" section:
    // "resupply targets exactly the units that didn't move/attack this
    // turn" -- CONFIRMED empirically, 43-record corpus diff, though the
    // exact Ghidra loop iterating `g_MoveOrderQueue` stays unisolated). Not
    // itself a roster-offset mirror (no single pinned bit backs it the way
    // `fired` maps toward the `+0xf0` cluster) -- a port-side bookkeeping
    // flag serving the SAME observed gate. Always false at build time (a
    // fresh battle has no orders issued yet, matching `fired`'s own
    // rationale); movement.cpp's executeMove sets it true on a successful
    // move, Task 10's attack handler will need to set it too (not done by
    // this task -- attack orders don't exist yet), and turn.cpp's
    // resetUnitsForNewTurn clears it at half-start alongside `fired`.
    bool movedThisHalf = false;

    // Resolved cross-reference indices (Roster::weaponIndex/leaderIndex/
    // unitTypeIndex — the exact resolution game_set.h already exposes for
    // UnitRecord; -1 = unresolved, same convention). Stored once here so
    // combat/movement/fire-estimate math doesn't re-search the roster's
    // join tables on every read.
    int weaponIdx = -1;
    int leaderIdx = -1;
    int unitTypeIdx = -1;

    // .UDT field 13 (roster.h's UnitRecord::arrivalTurn, udt.md): 0 = on the
    // map from battle start; >0 = the turn state_ArriveReinforcements
    // (004c0320, orders.md §5c) activates this unit. Mirrored onto EVERY
    // BattleUnit (not just pendingReinforcements' entries, which all carry a
    // nonzero value by construction — see buildBattleState) so
    // TurnController's due-check reads it straight off the BattleUnit
    // without a roster join: rules/ links PUBLIC cwg2_gamedata ONLY (the
    // plan's "Library layering" rule) and has no ScenarioSet to join
    // against.
    int arrivalTurn = 0;

    // Stage 6 Task 10 Commit C: this unit's own org's leader POOL
    // (`.ORG` field 19, `OrgRecord::leaderPool`), resolved once at build
    // time to `state.leaders` indices (skipping any id that doesn't
    // resolve) — the replacement-candidate list
    // `combat_DrlSelectAndReplaceLeader` (`FUN_00463600`+ family, combat.md's
    // Task 9b follow-up pass) draws from on a leader casualty. combat.md's
    // own "Open/bounded items" list #5 leaves that function's individual
    // tiered-search internals unpinned — this port's own reading uses the
    // ONE tier that maps onto real, corpus-pinned `.ORG`/`.LDR` data (the
    // org's own leader pool), skipping the dead engine's own
    // "g_CombatLeaderTable+0x2f/+0x38 dedicated second-in-command field"
    // tier (no live/static equivalent is pinned) and the "mint a fresh
    // default leader" tier (would require inventing an id/portrait this
    // port has no source for). Empty for a unit whose org has no pool or
    // doesn't resolve.
    std::vector<int> leaderPoolIdx;

    // Roster +0xa4..+0xa9 (combat.md "Task 10 dig" section, the DRL twin of
    // the dead engine's g_UnitBattleData+0x70 6-slot log): one flag per hex
    // direction (0..5, this port's OWN enumeration -- rules::hexDirection's
    // index into rules::hexNeighbors, not a claim about the original's own
    // numeric encoding, which doesn't matter externally -- only "opposite"
    // and "the other five" are behaviorally load-bearing, both preserved).
    // Index d set true means "this unit was attacked from direction d at
    // some point this battle" -- combat_DrlCheckRearAttack (00463840) reads
    // the OPPOSITE index to decide "rear attack", then writes the CURRENT
    // index (skipped for long-range attacks, per that function's own weapon-
    // range gate). combat_DrlResolveRetreatOrDestroy (00498be0) clears this
    // whole array on a successful retreat ("retreating resets facing
    // history", combat.md's own citation). All-false at build time (a fresh
    // battle has no combat history yet).
    std::array<bool, 6> attackedFromDir{};

    // Roster +0xac (unk_0x9c+0x10 in unitgfx.md/map_renderer.cpp's own
    // notation -- unk_0x9c is Ghidra's name for the field starting at raw
    // record offset +0x9c, so +0x10 more lands at the identical +0xac this
    // struct's other fields are cited against; already cross-documented at
    // combat.md:2262/ai.md:1061, just never linked to map_renderer.cpp's own
    // formerly-"UNRESOLVED" facing-override comment before issue #13's Stage
    // 8 Task 5 A1 pass). A per-unit STATE code: 0=active, 2=routed,
    // 3=unresolved third writer (00497040, not opened this pass),
    // 5=killed/destroyed (combat.cpp's own +0xac citation).
    //
    // WRITE, raw-disasm confirmed (all four do_the_combat wrappers --
    // 0048aba0:252,298-303, 0048c510:256,303,615,663, 0048dee0:171,
    // 0048e740:363,393 -- uniformly gate `if (outcome==2) {write +0xac=2}
    // else {no write}`): this fires ONLY on a MoraleOutcome::kRout
    // resolution, never on a plain kRetreat. The melee-family wrappers
    // (0048aba0/0048c510) each carry the write TWICE -- once for the
    // DEFENDER's own outcome (the defender-loop sites, 298-303/303,663) and
    // once for the ATTACKER's own second rout check (252/256) -- both roles
    // are exercised by this port's resolveMoraleOutcome (combat.cpp's
    // defender-side call ~:1616 and the kRangedMutual attacker-side call
    // ~:1771). CORRECTION (Stage 8 Task 5 fix round): the attacker-side
    // sites 252/256/615 were omitted from the original enumeration; 615 is
    // the actual write, a prior draft of this citation mis-cited the
    // if-gate line 613 instead. 0048dee0/0048e740 have only the
    // defender-loop write, no attacker-side duplicate. resolveRetreatOrDestroy's
    // kRout branch (below) is the exact hook -- this CLOSES that branch's
    // former "isn't fully walked this pass" citation. 3/5 are not written by
    // this port (dead units are evicted, never rendered -- see
    // resolveRetreatOrDestroy's own citation).
    //
    // RESET, raw-disasm confirmed: the ONLY writer of +0xac==0 anywhere in
    // the corpus is input_ApplyRallyCommand (0044c850, tag 'Y'), reached
    // exclusively via a PLAYER-INITIATED Rally UI action on a routed unit
    // (input_HandleUnitActionClick 00417d20 -> combat_DrlAttemptRally
    // 00463b40's success roll) -- NOT an automatic per-turn or per-move
    // clear. state_ResetUnitsForNewTurn (004c0970) does NOT touch it (only
    // the adjacent +0xa4..+0xa9 attackedFromDir log and the +0xa0 MP field).
    // While +0xac==2, the original also hard-BLOCKS movement outright
    // (state_ValidateMoveOrder 0045bd70:30) -- that block stays unported
    // (GH issue #20's own move-block half); the PLAYER-driven Rally UI
    // action/command pair (the 5-attempt `param_2==0` variant) also stays
    // unported -- but GH #20 is PARTIALLY landed (Stage 8 W3): the
    // AUTOMATIC single-roll variant (`combat_DrlAttemptRally`'s own
    // `param_2!=0` branch, `rules::attemptRally`) now runs every half-start
    // via `orders::sweepRoutedUnitsForRally` (orders.md §5d), which DOES
    // reset outcomeCode to 0 on success -- a second, real writer of
    // +0xac==0 alongside the still-unported manual 'Y' command, both
    // reachable in this port now.
    //
    // PORT DEVIATION (labeled, not a guess about 'Y'): before the automatic
    // rally sweep above landed, this port had no functional consequence
    // tied to outcomeCode other than the render pose -- with no reset at
    // all, a routed unit would render the fleeing pose while marching
    // normally, a visual state the ORIGINAL could never produce (its own
    // move-block prevents a routed unit from moving while posed). To keep
    // the port's visuals a strict subset of what the original could show,
    // `resolveAttack`'s caller-visible move path ALSO clears this to 0 on
    // the routed unit's next COMPLETED move -- see movement.cpp's own
    // citation at that write site (unchanged by the sweep above, a THIRD
    // writer of +0xac==0 this port carries that the original does not, for
    // the same visual-consistency reason).
    int outcomeCode = 0;

    // Roster `unk_0xd4+4` (combat.md's own "historyStat accumulator"
    // section) -- `refreshUnitMorale`'s (combat.cpp's own citation) own
    // `round(historyStat * 0.2)` consumer term. Written by `resolveAttack`
    // at the CR 0x18 (`CR_ATTACKER_UPDATE_HISTORY_STAT`) site, the ONLY
    // live dispatch of that rule in the whole engine (`0048aba0:608`,
    // kMelee dispatch only). PARTIAL port, disclosed at the write site:
    // the same roster slot also has other live writers this port doesn't
    // reach (attack-command subtype 3, the manual Rally command pair) --
    // see resolveAttack's own citation for the full trail.
    int historyStat = 0;
};

// The unit's own UNITTYPE.TXT id (roster.h's UnitRecord::unitTypeId, udt.md
// field 4 -- domain 1001-1012/2001-2004) -- NOT `unitTypeIdx`, which is an
// INDEX into the loaded SPREAD/UNITTYPE.TXT SpreadTable, not the id itself
// (game_set.h's Roster::unitTypeIndex). Needed wherever a consumer must
// match against an ID-keyed table row rather than a resolved row pointer --
// Stage 7 Task 6's own SOUNDFX.TXT UnitTypeID column (spread.md/av.md) is
// the first such consumer; going through `roster.units[rosterIndex]` here
// (rather than re-reading `unitTypeIdx`'s own UNITTYPE.TXT row) is the
// simpler of the two equally-correct paths, and this port's roster already
// carries the raw id as a typed field. -1 if `unit.rosterIndex` doesn't
// resolve to a real roster slot (never invent an id -- every other
// resolution in this file shares this same tolerance).
int unitTypeIdOf(const BattleUnit& unit, const Roster& roster);

// Runtime leader state (Stage 6 Task 10): health/assignment are NOT `.LDR`
// columns (roster.h's LeaderRecord has no health field -- purely a
// battle-runtime quantity, `g_LeaderTable`'s own `+0x78`, combat.md's
// "Live combat formula family" leader-death section). Indexed the SAME way
// `set.roster.leaders`/`BattleUnit::leaderIdx` already are (Roster::
// leaderIndex's own resolution) so no separate join table is needed.
struct LeaderState {
    // Initial value UNPINNED for the live engine specifically (no .LDR
    // column, no dyntrace of a fresh leader-table load this pass) -- 100
    // ("full health") is this port's own default, matching the dead
    // engine's own "mint a fresh default leader (health=99...)" fallback
    // shape (combat.md "Leader replacement") closely enough to not invent an
    // unrelated number, flagged here as an assumption pending a future pin.
    int health = 100;
    // Whether this leader currently commands a unit (combat_SelectReplacement
    // Leader's own "unassigned" candidate test, combat.md leader-replacement).
    // COMPUTED in buildBattleState: true iff some placed/pending unit names this
    // leader as its leaderIdx; a leader that only appears in an org leader POOL
    // (a same-side reserve, no unit commanded) is UNASSIGNED and thus an
    // eligible replacement candidate. Default false so the build's stamp is the
    // sole source of truth (Pass-4 tier port -- Tier A/B require the flag honest;
    // the old "always true" default masked reserves).
    bool assigned = false;
    // 0 = Confederate, 1 = Union. LeaderRecord carries no side column, so this
    // is derived in buildBattleState from the units that reference the leader
    // (commanding unit or org-pool member). Needed by the leader-replacement
    // Tier B same-side database scan (combat.cpp). A leader referenced by no
    // unit keeps the default 0 (Confederate) -- a rare orphan, flagged.
    int side = 0;
    // Copied verbatim from LeaderRecord::u6/u7/u8 at buildBattleState time
    // (roster.h's own citation -- the .LDR influence/organization/loyalty
    // triad). Stage 8 W2-D: combat.h's own leaderInfluenceValue citation
    // reads u6/u8 as the REAL replacement for the health stand-in; u7 has TWO
    // live port-side consumers as of Stage 9 Task 10 (statDamageSuccessProbability's
    // difficulty-2 arm AND the FUN_00466640 rest/dig-in cap, both via
    // `leaderU7For` -- combat.h/orders.cpp's own citations). Kept on
    // LeaderState rather than requiring every caller to thread the
    // Roster/LeaderRecord back in -- the same reasoning `health`/`assigned`/
    // `side` already follow.
    int u6 = 0;
    int u7 = 0;
    int u8 = 0;
};

// Per-side (0=Confederate, 1=Union) cumulative battle-loss accumulators.
// combat.md "Where losses go" documents four distinct global sets; set 1
// (g_AttackerCasualties/g_DefenderCasualties) is per-attack ROLE scratch,
// not a per-side battle total, and belongs to Task 10's CombatContext, not
// here. Sets 2-4 below are the per-side, battle-cumulative totals the
// after-action report reads (state.md's report data-source table).
struct LossTotals {
    // Set 2: killed/wounded sub-totals, exact 6-way split formula pinned in
    // combat.md "Killed-vs-wounded split". Confederate globals
    // _DAT_005e1754(killed)/_DAT_005f413c(wounded); Union
    // _DAT_005e1758(killed)/_DAT_005f4140(wounded).
    std::array<int, 2> killed{};
    std::array<int, 2> wounded{};

    // Set 3: per-side "units wiped out" tally, ALSO catches a defender's
    // surrendered strength (combat.md: "surrender is bookkept as a form of
    // elimination, not a fourth counter"). _DAT_005f4184 Confederate,
    // _DAT_005f4188 Union.
    std::array<int, 2> eliminated{};

    // Set 4: desertion tally, distinct from set 3's surrender bucket even
    // though both share one trigger function (combat.md "Surrender &
    // desertion"). _DAT_005e066c Confederate, _DAT_005e0670 Union.
    std::array<int, 2> deserted{};

    // combat_CheckForAndReplaceLeader's per-side leader-casualty tally
    // (_DAT_005f416c Confederate, _DAT_005f4174 Union) — ONE accumulator
    // per side covering BOTH the dead (<=0) and badly-wounded (1-40) health
    // bands combined; the mortally-wounded (41-60) band does NOT increment
    // it (combat.md "Leader replacement"; confirmed by direct read of
    // 00423ee0 at Stage 6 Task 5 spec review). state.md's report
    // data-source table previously listed separate "Leaders Killed"/
    // "Leaders Wounded" rows as both CONFIRMED against this same pair —
    // corrected there: one combined tally is confirmed, which report row
    // (if either) it feeds is its own open question, not resolved by
    // inventing a killed/wounded split here.
    std::array<int, 2> leadersLost{};

    // "Supply Captured" / "Weapon Cost Captured" report rows — state.md's
    // Task 4 pass explicitly could NOT locate either accumulator's writer
    // ("Supply Captured / Weapon Cost Captured | NOT LOCATED"). Zero-
    // initialized placeholders so the report screen (Task 13) has a slot to
    // read once a future RE pass finds the source; not wired by any Stage 6
    // task before then.
    std::array<int, 2> supplyCaptured{};
    std::array<int, 2> weaponCostCaptured{};

    // Stage 6 Task 10: the LIVE leader-casualty counters
    // (g_BattleLeadersKilledBySide/g_BattleLeadersWoundedBySide,
    // combat_DrlRollLeaderCasualty per combat.md's Task 9b follow-up pass) --
    // a genuinely SEPARATE pair from `leadersLost` above (the DEAD CR-
    // pipeline's own single combined tally, kept for RE completeness/
    // formula.h's own port). Unlike the dead engine, the LIVE one keeps
    // killed (health reaches exactly 0) and wounded (health drops but stays
    // >0) distinct -- Task 13's report screen should prefer these two over
    // `leadersLost` once it exists.
    std::array<int, 2> leadersKilled{};
    std::array<int, 2> leadersWounded{};
};

// The single mutable authority for a battle in progress. Built once by
// buildBattleState from an immutable ScenarioSet; combat/movement/turn code
// (Tasks 7-12) operate on it directly. gamedata/ stays a pure parsing layer
// (spec §Decisions 6) — nothing here is written back to ScenarioSet/UnitRecord.
struct BattleState {
    // On-board units at battle start, roster file order preserved (the
    // dyntrace lesson: roster index != id-1000, so order is the only stable
    // handle). Placement gate: hexId != 99999 && arrivalTurn == 0, the same
    // gate game_set.h's Placement already uses for Stage 5 rendering.
    std::vector<BattleUnit> units;

    // Units with arrivalTurn > 0: pre-built BattleUnits (all stat/side/men
    // fields populated via the same conversion buildBattleState uses for
    // units[]) that Task 7's TurnController moves into `units` once their
    // arrivalTurn is reached, per state_ArriveReinforcements's roster-side
    // mechanism (orders.md §5c's CORRECTED/SCOPED note — NOT the on-board
    // state_PlaceDueReinforcements twin).
    std::vector<BattleUnit> pendingReinforcements;

    // 0 = Confederate, 1 = Union. The side whose half is CURRENTLY active.
    // Seeded to `firstPlayer` by buildBattleState (NOT hardcoded to side 0)
    // and flipped each half by TurnController::endHalf. Original:
    // g_CurrentPlayer, which state_AdvanceTurnCampaign (004bf710) re-seeds to
    // first_player at every turn's FIRST half (0x3a0) and to !first_player for
    // the SECOND (0x3a1); the port's plain alternating flip reproduces that
    // exactly so long as the initial value is firstPlayer (orders.md §5a,
    // loader.md).
    int currentSide = 0;

    // The scenario's opening side -- the .SCF `first_player` key
    // (ScenarioInfo::firstPlayer; 0 = Confederate, 1 = Union), seeded by
    // buildBattleState. The SINGLE source of truth for "who plays the FIRST
    // half of every turn": loader_ReadNscScenario (00405080) seeds
    // g_CurrentPlayer = first_player at scenario load, and
    // state_AdvanceTurnCampaign (004bf710) re-seeds it every turn's first half
    // (loader.md, code-confirmed 0 = Confederate). Many scenarios open Union
    // (first_player=1, e.g. every Antietam .SCF), so the opener is NOT always
    // side 0. INDEPENDENT of BattleModel::playerSide (the human's chosen
    // viewing army) -- firstPlayer is who OPENS, not who the player commands.
    int firstPlayer = 0;
    int turn = 1;

    // VP/objective flag ownership by hexId (col*100+row -> capturing side
    // 0/1), consumed by MapRenderer::renderUnits for the flag-on-pole marker
    // (unitgfx.md gap 5: g_HexFlagGrid low-byte bits 0x10/0x20/0x30, drawn by
    // render_DrawHexGridOverlay 00451ea0). Task 6 moved this field here from
    // battle/battle_model.h's own app-level `vpHexOwner` placeholder (Stage
    // 5) -- same map, same semantics. Ownership is WRITTEN by movement.cpp's
    // executeMove (Task 8: the state_ExecuteMoveOrder VP-ownership writer,
    // 0045c1e0 -- unconditional, immediate, no message, every hex a unit
    // steps into). Task 12 adds the VP-POINT award that rides on the same
    // capture event (see vpAccrued/vpHexValue below). INITIAL ownership is
    // NOT seeded: the probable load-time source is .MHX field 7 (mhx.md's
    // "initial victory-hex ownership marker" -- 0/1/2 collapsing to the
    // runtime 0/1 side domain, "probable, not corpus-verified"), left
    // unwired this task (a unit that never re-captures a hex it started on
    // shows no flag) -- flagged for Task 13/15, matching that field's own
    // unconfirmed status.
    std::unordered_map<int, int> vpOwner;

    // Per-side (0=Confederate, 1=Union) victory-point accumulators, both fed
    // by the ONE located writer, input_ApplyOrgCaptureCommand (0044cfa0, the
    // 'E' order tag -- comments.d/av.tsv): on the CAPTURE EVENT (a unit of
    // `side` occupying a hex flips its ownership) it reads that hex's own
    // .MHX field-8 per-side award (MapHex::list8[side], docs/formats/mhx.md
    // field-8 row: "per-side victory-hex capture VP value, NOT a terrain
    // modifier") and adds it to BOTH members below in the same two lines.
    // movement.cpp's executeMove is the port's writer.
    //
    // VP ACCRUAL MECHANISM (Task 4 + Task 12, re-verified against the
    // shards): CAPTURE-DRIVEN, not a per-turn passive tick. state.md's
    // "Per-turn VP accrual" resolution found NO separate recurring award for
    // hexes already held; gameplay.md's "Victory Points changes turn to turn"
    // is fully explained by fresh captures landing on different turns. So
    // there is no per-turn accumulate step in TurnController -- the capture
    // path is the only writer.
    //
    // vpAccrued == g_BattleVpBySide (007d0fb0): the endgame "Victory Points
    // from Victory Hexes" total AND the value campaign_ComputeBattleOutcome
    // grades on (turn.h's computeBattleOutcome divides vpAccrued[side] by
    // vpAccrued[1-side]).
    std::array<int, 2> vpAccrued{};
    // vpHexValue == g_VpHexValueBySide (004ec1a4): the mid-battle "Value of
    // Controlled Victory Hexes" row. The located writer increments it by the
    // SAME award in the SAME two lines as vpAccrued, so with only that writer
    // the two are numerically identical (state.md's data-source table marks
    // both HYPOTHESIS -- the report-row PAINTER that would confirm distinct
    // semantics was not located). NO decrement-on-loss writer was found, so
    // "Value of Controlled" does NOT drop when a hex is recaptured by the
    // enemy -- a known divergence from the row's plain-English meaning,
    // flagged for Task 13/15. Kept a DISTINCT member (not folded into
    // vpAccrued) so Task 13 reads each report row from its own pinned global,
    // and a future pass that finds the decrement path has a slot to wire it.
    std::array<int, 2> vpHexValue{};

    // g_SupplyPoolConfederate/g_SupplyPoolUnion (orders.md §3c), indexed by
    // side. RESOLVED (Stage 6 dyntrace 2026-07-12, orders.md §9): the
    // initial value is plain `.SCF`'s own `supply=[Confed,Union]` key
    // (scf.md's already-parsed `ScenarioInfo::supply`) -- a pristine-turn-1
    // dump against BULL1 read both globals at exactly 10000/40000, matching
    // BULL1.SCF's own `supply=10000,40000` verbatim. buildBattleState wires
    // this from `set.info.supply`; the array default-initializes to {0,0}
    // only as a defensive fallback for a malformed scenario missing the
    // key (rules/ never throws on that), not a claim about the original.
    std::array<int, 2> supplyPool{};

    LossTotals losses;

    // Runtime leader state, ONE entry per `set.roster.leaders` row, same
    // index space as `BattleUnit::leaderIdx`/`Roster::leaderIndex` (Stage 6
    // Task 10). Built once by buildBattleState, all-default (full health,
    // assigned) since a fresh battle has no combat history.
    std::vector<LeaderState> leaders;

    // Roster-order-stable index into `units` for every unit occupying
    // `hexId`, mirroring game_set.h's Placement::unitsAt contract (Stage 5's
    // stack-cycling consumers, Task 6, read this the same way). Empty
    // (never null) when no unit occupies the hex.
    const std::vector<int>& unitsAt(int hexId) const;

    // The reverse of BattleUnit::rosterIndex: which `units` slot (if any)
    // a given roster index landed in. nullopt when that roster unit never
    // made it into `units` -- it was off-board at battle start or is a
    // pending reinforcement (buildBattleState's three-way split; check
    // pendingReinforcements for the latter). For callers that only have a
    // ROSTER index from roster-level logic (BattleScreen's org-priority
    // auto-select scan walks Roster/OrgRecord, which BattleUnit doesn't
    // mirror) and need to land in `units`'/`selectedUnit`'s own index
    // space. O(units.size()) linear scan -- callers use this once per
    // selection event, not per frame, so a reverse map isn't worth the
    // extra bookkeeping.
    std::optional<int> stateIndexForRoster(int rosterIndex) const;

    // Appends `unit` to `units` and records its new index in
    // `unitsByHex_[unit.hexId]`, keeping the two in lockstep the same way
    // buildBattleState's own construction loop does — the mutation seam
    // this file's own signpost comment (below) used to reserve for "Task 8
    // adds it"; Task 7 needed it first, for reinforcement arrival
    // (TurnController::endHalf moving a pendingReinforcements entry onto
    // the board at its own authored hexId, orders.md §5c). Task 8 extends
    // this file with `moveUnit` for the hex-to-hex case the same way, using
    // this same private-map-via-member-function pattern rather than a
    // second escape hatch. Does NOT enforce the stacking cap
    // buildBattleState's load-time check applies — runtime stacking
    // legality is the CALLER's job (orders.md: normal movement enforces it
    // via reachability, not a hard error at the mutation site;
    // TurnController checks `unitsAt(unit.hexId).size() < 2` itself before
    // calling this for a reinforcement). Returns the new unit's index into
    // `units`.
    int addUnit(BattleUnit unit);

    // Task 8's own extension of the mutation seam above: relocates
    // `units[unitIdx]` from its current hex to `toHexId`, keeping
    // `unitsByHex_` in lockstep (erase from the old hex's occupant list,
    // append to the new one) the same way addUnit keeps a freshly-appended
    // unit in lockstep. This is the ONLY writer of BattleUnit::hexId for an
    // already-on-board unit — rules/movement.cpp's executeMove calls this
    // once per completed move (not once per stepped hex: the original's own
    // per-hex board write, orders.md's "MOVE EXECUTOR" section, is an
    // animation/camera-recenter concern the UI layer owns via the path
    // executeMove also returns, not a BattleState invariant this pure-logic
    // layer needs to model incrementally). Does NOT enforce the stacking
    // cap or terrain legality — same "caller's job" contract as addUnit;
    // movement.cpp's legalMoves/executeMove are the ones that check before
    // calling this.
    void moveUnit(int unitIdx, int toHexId);

    // The destroyed/surrendered counterpart to moveUnit's own erase-half —
    // removes `units[unitIdx]` from `unitsByHex_` at its CURRENT hex WITHOUT
    // relocating it anywhere (there is no destination; the unit is gone).
    // Wave 5 Task C (corpse-eviction fix): combat.md's own
    // combat_DrlResolveRetreatOrDestroy pseudocode ends its trapped-destroy
    // branch with "remove the unit from the board" — a destroyed unit
    // disappears from the original's map entirely, it doesn't linger as a
    // hex occupant. combat.cpp's resolveRetreatOrDestroy (trapped branch) and
    // applyCasualtySeverity (casualties-alone-zero-men branch) are the two
    // real sites that set a unit's `men` to 0 as a kill rather than a
    // retreat/rout move; both now call this so `unitsAt()` stops returning a
    // 0-men "corpse" the instant it dies — before this fix a dead unit stayed
    // a hex occupant forever: still counted by the 2-unit stacking cap, still
    // `canAttackHex`-targetable, still sortable into the attack's defender
    // set by the Stack==2 ordering, and (since the per-defender loop already
    // skips `men<=0`) capable of silently absorbing an attack that resolves
    // to 0 casualties while still spending the attacker's supply — the exact
    // Specialist-vs-(dead artillery + live infantry) repro this fix closes
    // (combat_test.cpp). `unit.hexId` itself is left UNCHANGED (same
    // "old hex" half moveUnit leaves alone once it erases from it) — nothing
    // downstream reads a destroyed unit's hexId as "still occupying it",
    // every occupancy question goes through `unitsAt()`. Idempotent: erasing
    // an index already absent from the hex's occupant list is a no-op, so
    // calling this more than once for the same unit is harmless.
    void evictUnit(int unitIdx);

    // Stage 9 save/load Task 3: rebuilds `unitsByHex_` from scratch, purely
    // from `units[i].hexId` -- the index is DEFINITIONALLY reconstructible
    // from that field alone (its own invariant, kept by addUnit/moveUnit/
    // evictUnit above: `unitsByHex_[h]` is exactly "which `units` slots have
    // hexId==h", nothing else ever feeds it). Exists for a BattleState that
    // was bulk-populated OUTSIDE those three mutators -- `save_file.cpp`'s
    // `parseSaveText` fills `units` via a plain loop of `push_back` calls
    // (the save format stores each unit's own hexId directly, the same
    // field this rebuild reads), the same "bulk-construct, then fix the
    // index" shape `buildBattleState`'s own loop uses internally before its
    // very first unit exists to index. `BattleModel`'s restore constructor
    // (`battle/battle_model.h`) is the caller for the load path; call sites
    // elsewhere are free to use it too. Idempotent and cheap (clears then
    // rebuilds) -- safe to call on an already-consistent state (e.g. one
    // built the normal `buildBattleState` way) as a defensive no-op.
    // `pendingReinforcements` is NOT indexed here, matching `unitsByHex_`'s
    // existing contract: only on-board `units` ever occupy a hex.
    //
    // CORRECTION (T3 spec review, coordinator-ruled 76781e4): the
    // "definitionally reconstructible from hexId alone" claim above holds
    // for MEMBERSHIP ONLY -- which `units` slots occupy a hex, as an
    // unordered set. It does NOT hold for per-hex ORDER: this rebuild
    // always produces ascending-index order for a multi-occupant hex,
    // which silently DISCARDS the real arrival order whenever it wasn't
    // already ascending (e.g. a higher-index unit that moved onto a hex
    // a lower-index unit already held). Order is arrival HISTORY, not a
    // function of hexId, and it is combat-consequential: `combat.cpp`'s
    // `fixupDefenderSet` reads `unitsAt(hex)[0]` as the return-fire
    // shooter absent an artillery-sort tiebreak, and `checkRearAttack`
    // reads `occupants[0]` directly. `applyHexOrder`/
    // `multiOccupantHexOrders` below are the seam that saves/restores
    // order separately from this membership-only rebuild.
    void rebuildUnitIndex();

    // Stage 9 save/load Task 3 quality round (dedup): the pure permutation
    // check `applyHexOrder` below applies, split out so a caller validating
    // a WHOLE BATCH of hexOrders entries before committing any of them
    // (`BattleModel`'s restore constructor's own ALL-OR-NOTHING loop) can
    // reuse the exact same check rather than re-deriving its own
    // sorted-copy comparison. True iff `order` is a permutation of
    // `unitsAt(hexId)`'s CURRENT membership (same multiset, any order) --
    // no mutation either way.
    bool isValidHexOrder(int hexId, const std::vector<int>& order) const;

    // Stage 9 save/load Task 3 fix round (coordinator-ruled 76781e4):
    // overwrites hex `hexId`'s occupant order to `order`, but ONLY if
    // `isValidHexOrder(hexId, order)` holds -- returns false and leaves
    // `unitsByHex_` untouched otherwise. The permutation check is the
    // load-bearing safety net: a caller (the load path) restoring order
    // data for a hex whose membership doesn't actually match anymore
    // (corrupt/hand-edited save, or a BattleState that has since diverged)
    // would otherwise silently install a bogus occupant list -- `unitsAt`
    // returning indices that don't belong to that hex, or dropping ones
    // that do, is exactly the kind of silently-wrong state this file's
    // other mutators (addUnit/moveUnit/evictUnit) are structured to make
    // impossible by construction; this is the same guarantee for the
    // one mutator that takes caller-supplied data rather than deriving
    // its own. `save_file.cpp`'s `parseSaveText` is the intended caller
    // (validating `[stacks]` entries against the membership its own
    // `rebuildUnitIndex()` call just established); `BattleModel`'s
    // restore constructor calls it a second time (from `SaveGame::
    // hexOrders`, a plain-typed copy of the same data) since its own
    // unconditional `rebuildUnitIndex()` call re-flattens order back to
    // ascending first.
    bool applyHexOrder(int hexId, const std::vector<int>& order);

    // Stage 9 save/load Task 3 fix round: the save-side counterpart to
    // `applyHexOrder` -- one (hexId, occupant order) pair per hex
    // currently holding 2+ occupants (a single-occupant or empty hex has
    // no order to lose, so no entry), sorted by hexId for a deterministic,
    // fixpoint-stable output (the same rationale `vpOwner`'s own sorted
    // save_file.cpp emission already documents -- `unitsByHex_` is an
    // `unordered_map`, so its OWN bucket order is not itself meaningful or
    // stable). `BattleScreen::buildSaveGame()` is the intended caller.
    std::vector<std::pair<int, std::vector<int>>> multiOccupantHexOrders() const;

private:
    friend BattleState buildBattleState(const ScenarioSet& set);

    // Built once by buildBattleState alongside `units`, then kept in
    // lockstep ONLY by BattleState's own member functions: `addUnit` above
    // (Task 7) and Task 8's forthcoming `moveUnit`. No other code touches
    // this map directly — member functions are the sole writers, keeping
    // the hex-index invariant in exactly one place, the same guarantee this
    // comment used to describe as "no update path yet, by design" before
    // Task 7 added the first one.
    std::unordered_map<int, std::vector<int>> unitsByHex_;
};

// Builds a BattleState from an immutable ScenarioSet: copies placed units
// (hexId != 99999 && arrivalTurn == 0) into `units` in roster file order,
// reinforcements (arrivalTurn > 0) into `pendingReinforcements`, and units
// that are neither (permanently off-board, arrivalTurn == 0) into neither —
// the same three-way split game_set.h's Placement doc comment already
// documents for Stage 5 rendering. Enforces the LOAD-time stacking cap
// (00405ff0's "Too many units per hex" — orders.md: a load-time
// scenario-authoring check, distinct from the runtime reachability gate):
// a third at-start unit sharing a hex with two already-placed units throws
// std::runtime_error naming the hex and the offending unit ids. Never
// triggered by the shipped corpus (corpus_battle_test.cpp), matching
// orders.md's framing that this guards malformed/hand-edited scenarios, not
// anything the shipped 213 ever author.
BattleState buildBattleState(const ScenarioSet& set);

}  // namespace cwg2
