#pragma once

// GENERATED -- do not edit by hand. Stage 16 T2a: the owner's oracle capture of HARDEE1 melee attacks a2-a5
// (2026-07-31; standing owner permission to commit artifacts derived from his dumps). Source dumps:
// re/dumps/dyntrace-oracle-w3/20260731T105605_after-attack-1 .. 20260731T110132_after-attack-5
// (.roster.bin: roster base 0x011462f0, 49 units, stride 0xf8; .combo.bin: 0x519e30..0x519e7c).
// Regenerate / check (from the repo root):
//   python3 re/scripts/dyntrace_oracle_fixture.py > engine/tests/melee_oracle_fixture.h
//   python3 re/scripts/dyntrace_oracle_fixture.py --check engine/tests/melee_oracle_fixture.h
// Notes: re/notes/combat.md "Stage 16 T2a" (the oracle fit: Stage 16 evidence oracle-fit/INDEX.md).
//
// Session facts (oracle-fit F1, PINNED by exact arithmetic): Beginner (p = 65), day phase on both turns
// (boost 0). From the roster diffs: a2 is in the same Confederate half as a1; a turn boundary lies between
// the a2 and a3 dumps; a3, a4, a5 are in the next Confederate half. All four are ordinary 0048aba0 melee
// attacks on Hall's Bde (2021, hex 6959) with one defender and one attacker each.
//
// Data only: no logic, no port types beyond DecrementSource.

#include <array>

#include "rules/stat_roller.h"  // DecrementSource

namespace cwg2::oracle {

// One roster record as dumped. Offsets: men +0xbc, stat7 +0x74, stat8 +0x78, stat9 +0x7c, stat10 +0x84,
// stat11 +0x88, supply +0x9c, formation +0xb0, dugIn +0xd0, hexId +0x8c, outcomeCode +0xac, leaderIdx
// +0x6c (low 16 bits as dumped: the leader reference, unchanged in every dump), attackedFrom
// +0xa4..+0xa9 (one byte per direction), defensesThisTurn +0xcc, historyStat +0xd8 (the morale-history
// input, BattleUnit::historyStat).
struct OracleUnitRow {
    const char* dump;
    int rosterId;
    int men, stat7, stat8, stat9, stat10, stat11, supply, formation;
    bool dugIn;
    int hexId, outcomeCode, leaderIdx;
    std::array<bool, 6> attackedFrom;
    int defensesThisTurn;
    int historyStat;
};

// The participants of a2-a5 (2021 defender; 1010, 1009, 1013 attackers; none has a hex mate in any dump)
// in every dump from after-attack-1 (a2's "before") to after-attack-5 (a5's "after"). An attack's before
// row is the previous dump's; its after row is its own dump's. NOT attack-instant values (do not tune
// against them): a2's attacker 1010 starts from its after-attack-1 row, before its move to 6960
// (kOracleBoard holds the attack hex): its stat9 90 is the unrefreshed initial value (the four units that
// moved in that window without attacking refreshed to 73-77) and its move points were 13 minus the move;
// a3's attacker 1009 carries the pre-boundary stat9 77 (the a2/a3 boundary refreshed stat9 roster-wide);
// 2021's after-attack-2 row predates the turn boundary (see kA3InferredStart).
inline constexpr OracleUnitRow kOracleUnits[] = {
    // after-attack-1
    {"after-attack-1", 2021, 977, 77, 72, 72, 71, 63, 8, 1, false, 6959, 0, 60008,
     {false, false, false, false, false, false}, 0, 0},
    {"after-attack-1", 1010, 1874, 86, 79, 90, 70, 64, 8, 1, false, 6961, 0, 20120,
     {false, false, false, false, false, false}, 0, 0},
    {"after-attack-1", 1009, 1935, 86, 77, 90, 68, 64, 8, 1, false, 7060, 0, 20572,
     {false, false, false, false, false, false}, 0, 0},
    {"after-attack-1", 1013, 1471, 83, 76, 90, 69, 63, 8, 1, false, 6861, 0, 20555,
     {false, false, false, false, false, false}, 0, 0},
    // after-attack-2
    {"after-attack-2", 2021, 896, 67, 55, 63, 71, 63, 7, 1, false, 6959, 0, 60008,
     {false, false, false, true, false, false}, 1, 2},
    {"after-attack-2", 1010, 1807, 80, 70, 70, 70, 64, 7, 1, false, 6960, 0, 20120,
     {false, false, false, false, false, false}, 0, -2},
    {"after-attack-2", 1009, 1935, 86, 77, 77, 68, 64, 8, 1, false, 7059, 0, 20572,
     {false, false, false, false, false, false}, 0, 0},
    {"after-attack-2", 1013, 1471, 83, 76, 73, 69, 63, 8, 1, false, 6859, 0, 20555,
     {false, false, false, false, false, false}, 0, 0},
    // after-attack-3
    {"after-attack-3", 2021, 821, 61, 40, 59, 71, 63, 6, 1, false, 6959, 0, 60008,
     {false, false, true, false, false, false}, 1, 12},
    {"after-attack-3", 1010, 1807, 80, 70, 70, 70, 64, 7, 1, false, 6960, 0, 20120,
     {false, false, false, false, false, false}, 0, 0},
    {"after-attack-3", 1009, 1887, 81, 70, 73, 68, 64, 7, 1, false, 7059, 0, 20572,
     {false, false, false, false, false, false}, 0, -2},
    {"after-attack-3", 1013, 1471, 83, 76, 73, 69, 63, 8, 1, false, 6859, 0, 20555,
     {false, false, false, false, false, false}, 0, 0},
    // after-attack-4
    {"after-attack-4", 2021, 768, 49, 19, 50, 71, 63, 5, 1, false, 6959, 0, 60008,
     {false, false, true, true, false, false}, 2, 14},
    {"after-attack-4", 1010, 1783, 76, 64, 68, 70, 64, 6, 1, false, 6960, 0, 20120,
     {false, false, false, false, false, false}, 0, -2},
    {"after-attack-4", 1009, 1887, 81, 70, 73, 68, 64, 7, 1, false, 7059, 0, 20572,
     {false, false, false, false, false, false}, 0, -2},
    {"after-attack-4", 1013, 1471, 83, 76, 73, 69, 63, 8, 1, false, 6859, 0, 20555,
     {false, false, false, false, false, false}, 0, 0},
    // after-attack-5
    {"after-attack-5", 2021, 737, 35, 1, 39, 71, 63, 2, 1, false, 6958, 0, 60008,
     {false, false, false, false, false, false}, 3, 8},
    {"after-attack-5", 1010, 1783, 76, 64, 68, 70, 64, 6, 1, false, 6860, 0, 20120,
     {false, false, false, false, false, false}, 0, 4},
    {"after-attack-5", 1009, 1887, 81, 70, 73, 68, 64, 7, 1, false, 7059, 0, 20572,
     {false, false, false, false, false, false}, 0, 4},
    {"after-attack-5", 1013, 1469, 82, 74, 75, 69, 63, 7, 1, false, 6959, 0, 20555,
     {false, false, false, false, false, false}, 0, 16},
};

// a3's start for 2021, INFERRED (NOT ESTABLISHED). stat7 72 / stat8 60 / men 896 is the UNIQUE exact
// solution of the a3 replay (oracle-fit fit-a3-search.txt): the after-attack-2 dump (67/55) plus +5/+5
// gained at the turn boundary. +5 = f(7, 65) is the deterministic Rest gain the resting Confederate units
// (side 0) show -- a cross-side analogy; the mechanism for 2021 is open (T2b T-pin: the auto-Rest sweep
// 004c00b0 via 004c0070, or the settling pair; the dumps show no resupply: supply stays 7). historyStat 10
// is inferred: each defence adds +2 to +0xd8 (a2 0 -> 2, a4 12 -> 14) and 2021 reads 12 after a3, so 12 - 2
// (it matters: CR 0x1d at 48ade4 refreshes the defender's stat9 with round(0.2 * h) before 00464330).
// stat9 63 is the after-attack-2 value and known STALE: the boundary refreshed stat9 roster-wide; the
// value at a3's start is unknown. attackedFrom and defensesThisTurn are the turn reset's (004c0970) zeros,
// read off the after-attack-3 dump (byte 3 cleared, +0xcc 1 -> 0 -> 1).
inline constexpr OracleUnitRow kA3InferredStart =
    {"inferred-a3-start", 2021, 896, 72, 60, 63, 71, 63, 7, 1, false, 6959, 0, 60008,
        {false, false, false, false, false, false}, 0, 10};

// Roster +0xd4, the combat counter (#140), of a1-a5's participants in every dump (Stage 41). HARDEE1.UDT's
// f26 seeds are all 0, and nothing resets the counter, so a3's inferred start for 2021 keeps its
// after-attack-2 value. a1 (0048e740): the battery 1018 +1, 2021 0.
struct OracleCounterRow {
    const char* dump;
    int rosterId;
    int combatCounter;
};
inline constexpr OracleCounterRow kOracleCombatCounter[] = {
    {"after-attack-1", 2021, 0},
    {"after-attack-1", 1010, 0},
    {"after-attack-1", 1009, 0},
    {"after-attack-1", 1013, 0},
    {"after-attack-1", 1018, 1},
    {"after-attack-2", 2021, 2},
    {"after-attack-2", 1010, 2},
    {"after-attack-2", 1009, 0},
    {"after-attack-2", 1013, 0},
    {"after-attack-3", 2021, 4},
    {"after-attack-3", 1010, 2},
    {"after-attack-3", 1009, 2},
    {"after-attack-3", 1013, 0},
    {"after-attack-4", 2021, 6},
    {"after-attack-4", 1010, 4},
    {"after-attack-4", 1009, 2},
    {"after-attack-4", 1013, 0},
    {"after-attack-5", 2021, 8},
    {"after-attack-5", 1010, 4},
    {"after-attack-5", 1009, 2},
    {"after-attack-5", 1013, 2},
};

// The combo block per dump (0x519e30..0x519e7c, oracle-fit F1). defender/attacker: roster ids of the
// D0, D1, A0, A1 slots (the dump stores roster-table indices; -1 = beyond the slot count, where the dump
// holds 0). slotOutcome: DO0, DO1, AO, A1. menLost: the per-slot men-lost accumulators. firePower: DF0,
// DF1, AF -- the RAW 004654d0 results stored before any scaling (48adcc, 48b05d), i.e. the injected
// amounts of the replay (a5's ARE scaled afterwards: round(135 * 0.25) = 34, round(2016 * 0.5) = 1008).
struct OracleComboRow {
    const char* dump;
    int defender[2], attacker[2], slotOutcome[4], menLost[4], firePower[3], defenderHex, attackerHex,
        defenderCount, attackerCount;
};
inline constexpr OracleComboRow kOracleCombos[] = {
    {"after-attack-2", {2021, -1}, {1010, -1}, {0, 0, 0, 0}, {81, 0, 67, 0}, {1015, 0, 2612}, 6959, 6960, 1, 1},
    {"after-attack-3", {2021, -1}, {1009, -1}, {0, 0, 0, 0}, {75, 0, 48, 0}, {960, 0, 2656}, 6959, 7059, 1, 1},
    {"after-attack-4", {2021, -1}, {1010, -1}, {0, 0, 0, 0}, {53, 0, 24, 0}, {398, 0, 2320}, 6959, 6960, 1, 1},
    {"after-attack-5", {2021, -1}, {1013, -1}, {1, 0, 0, 0}, {31, 0, 2, 0}, {135, 0, 2016}, 6959, 6859, 1, 1},
};

// "No leader was hit in a2-a5": INFERRED from the leader reference (+0x6c) being unchanged in every dump,
// not pinned by arithmetic. The replay skips the leader rolls (AttackTestSeam::noLeaderHit: no roll and no
// draw, so a skipped roll is not counted in AttackResult::leadersCasualty -- a skip, not a scored miss).
inline constexpr bool kOracleNoLeaderHit = true;
// The 00466b80 success percentage of every call in the session (Beginner).
inline constexpr int kOracleP = 65;

// Every hex at the instant of each attack (index 0..3 = a2..a5), for every unit of the roster: the combo
// block's hexes for the two participants, the attack's own after dump for everyone else (the moves inside
// a window precede its attack). The port's HARDEE1 start positions differ (2021 starts at 6856), so the
// replay places every unit from this table.
struct OracleBoardRow {
    int rosterId;
    std::array<int, 4> hexAtAttack;
};
inline constexpr OracleBoardRow kOracleBoard[] = {
    {1000, {7754, 7754, 7754, 7754}},
    {1001, {7654, 7654, 7654, 7654}},
    {1002, {7655, 7655, 7655, 7655}},
    {1003, {7755, 7755, 7755, 7755}},
    {1004, {7557, 7557, 7557, 7557}},
    {1005, {7458, 7458, 7458, 7458}},
    {1006, {7656, 7656, 7656, 7656}},
    {1007, {7558, 7558, 7558, 7558}},
    {1008, {7756, 7756, 7756, 7756}},
    {1009, {7059, 7059, 7059, 7059}},
    {1010, {6960, 6960, 6960, 6860}},
    {1011, {7159, 7159, 7159, 7159}},
    {1012, {7058, 7058, 7058, 7058}},
    {1013, {6859, 6859, 6859, 6859}},
    {1014, {6761, 6759, 6759, 6759}},
    {1015, {6660, 6659, 6659, 6659}},
    {1016, {6560, 6560, 6560, 6560}},
    {1017, {7362, 7362, 7362, 7362}},
    {1018, {6762, 6762, 6762, 6762}},
    {1019, {7061, 7061, 7061, 7061}},
    {1020, {7559, 7559, 7559, 7559}},
    {1021, {7756, 7756, 7756, 7756}},
    {2000, {7254, 7355, 7355, 7355}},
    {2001, {7354, 7354, 7354, 7354}},
    {2002, {7254, 7254, 7254, 7254}},
    {2003, {7253, 7353, 7353, 7353}},
    {2004, {7154, 7155, 7155, 7155}},
    {2005, {7354, 7354, 7354, 7354}},
    {2006, {6848, 6848, 6848, 6848}},
    {2007, {6849, 6751, 6751, 6751}},
    {2008, {6748, 6650, 6650, 6650}},
    {2009, {6852, 6852, 6852, 6852}},
    {2010, {6851, 6752, 6752, 6752}},
    {2011, {6850, 6850, 6850, 6850}},
    {2012, {6850, 6850, 6850, 6850}},
    {2013, {7050, 7050, 7050, 7050}},
    {2014, {6848, 6848, 6848, 6848}},
    {2015, {6847, 6947, 6947, 6947}},
    {2016, {6954, 6954, 6954, 6954}},
    {2017, {6853, 6853, 6853, 6853}},
    {2018, {6854, 6954, 6954, 6954}},
    {2019, {6955, 6955, 6955, 6955}},
    {2020, {6854, 6854, 6854, 6854}},
    {2021, {6959, 6959, 6959, 6959}},
    {2022, {6858, 6858, 6858, 6858}},
    {2023, {6858, 6858, 6858, 6858}},
    {2024, {7049, 7049, 7049, 7049}},
    {2025, {7251, 7251, 7251, 7251}},
    {2026, {6953, 6953, 6953, 6953}},
};

// Every 00466b80 call of 0048aba0 exchange 1 for a2..a5 in call order (re/notes/combat.md "Stage 16 T2a"
// call-site table), with N (boost included) and the value before and after; a5 adds the 00498be0 found
// branch. N = 0 calls are listed (the original calls 00466b80 with N = 0). `kind`: terrain 3 (defender,
// 00466870/00466730 kind 3) or 4 (attacker, kind 4); found branch 5; hot-lead 3 on the defender, 4 on the
// attacker (the port's role label; 004674e0/00467640 take no kind). before/after are DERIVED with
// f(N, 65) from the dumped stats; the f(N) test checks every chain against the dump rows. `severity` is
// the 00462700 ratio of the shot (hot-lead rows only; it gives the row's N through 004674e0/00467640's
// pct), computed from the dump values and the stored DF/AF (oracle-fit fit-out.txt).
// The port's two-exchange sequence would add a second terrain pair and a second hot-lead pair per unit
// (16 calls per attack instead of 8); the dumps fit exactly one exchange (oracle-fit F2).
struct OracleDecrementRow {
    int attack;  // 2..5
    int rosterId;
    DecrementSource source;
    int kind, stat, n, before, after;
    double severity;
};
inline constexpr OracleDecrementRow kOracleDecrements[] = {
    {2, 1010, DecrementSource::kHotLead, 4, 8, 11, 79, 71, 0.04770051},
    {2, 1010, DecrementSource::kHotLead, 4, 7, 6, 86, 81, 0.04770051},
    {2, 2021, DecrementSource::kTerrain, 3, 8, 4, 72, 68, 0.0},
    {2, 2021, DecrementSource::kTerrain, 3, 7, 2, 77, 75, 0.0},
    {2, 2021, DecrementSource::kHotLead, 3, 8, 22, 68, 55, 0.13506491},
    {2, 2021, DecrementSource::kHotLead, 3, 7, 11, 75, 67, 0.13506491},
    {2, 1010, DecrementSource::kTerrain, 4, 8, 1, 71, 70, 0.0},
    {2, 1010, DecrementSource::kTerrain, 4, 7, 1, 81, 80, 0.0},
    {3, 1009, DecrementSource::kHotLead, 4, 8, 8, 77, 72, 0.03321477},
    {3, 1009, DecrementSource::kHotLead, 4, 7, 4, 86, 82, 0.03321477},
    {3, 2021, DecrementSource::kTerrain, 3, 8, 4, 60, 56, 0.0},
    {3, 2021, DecrementSource::kTerrain, 3, 7, 2, 72, 70, 0.0},
    {3, 2021, DecrementSource::kHotLead, 3, 8, 25, 56, 40, 0.16224096},
    {3, 2021, DecrementSource::kHotLead, 3, 7, 12, 70, 61, 0.16224096},
    {3, 1009, DecrementSource::kTerrain, 4, 8, 2, 72, 70, 0.0},
    {3, 1009, DecrementSource::kTerrain, 4, 7, 1, 82, 81, 0.0},
    {4, 1010, DecrementSource::kHotLead, 4, 8, 5, 70, 65, 0.02016015},
    {4, 1010, DecrementSource::kHotLead, 4, 7, 3, 80, 77, 0.02016015},
    {4, 2021, DecrementSource::kTerrain, 3, 8, 4, 40, 36, 0.0},
    {4, 2021, DecrementSource::kTerrain, 3, 7, 2, 61, 59, 0.0},
    {4, 2021, DecrementSource::kHotLead, 3, 8, 26, 36, 19, 0.17856961},
    {4, 2021, DecrementSource::kHotLead, 3, 7, 13, 59, 49, 0.17856961},
    {4, 1010, DecrementSource::kTerrain, 4, 8, 1, 65, 64, 0.0},
    {4, 1010, DecrementSource::kTerrain, 4, 7, 1, 77, 76, 0.0},
    {5, 1013, DecrementSource::kHotLead, 4, 8, 1, 76, 75, 0.00183160},
    {5, 1013, DecrementSource::kHotLead, 4, 7, 0, 83, 83, 0.00183160},
    {5, 2021, DecrementSource::kTerrain, 3, 8, 4, 19, 15, 0.0},
    {5, 2021, DecrementSource::kTerrain, 3, 7, 2, 49, 47, 0.0},
    {5, 2021, DecrementSource::kHotLead, 3, 8, 26, 15, 1, 0.18238061},
    {5, 2021, DecrementSource::kHotLead, 3, 7, 13, 47, 37, 0.18238061},
    {5, 1013, DecrementSource::kTerrain, 4, 8, 1, 75, 74, 0.0},
    {5, 1013, DecrementSource::kTerrain, 4, 7, 1, 83, 82, 0.0},
    {5, 2021, DecrementSource::kFoundBranch, 5, 8, 4, 1, 1, 0.0},
    {5, 2021, DecrementSource::kFoundBranch, 5, 7, 2, 37, 35, 0.0},
};

// f(N, 65) for N = 0..30: 00466b80's return when it reseeds srand(0) (466cb3) and counts rand() % 100 < 65
// over N draws of the MSVC LCG (seed * 0x343fd + 0x269ec3, (seed >> 16) & 0x7fff) -- oracle-fit
// rng0-table.txt. The one f table of the tests (T2b's roller test compares against it).
inline constexpr std::array<int, 31> kOracleF65 = {
    0, 1, 2, 3, 4, 5, 5, 5, 5, 6, 7, 8, 9, 10, 10, 11, 12, 13, 13, 13, 13, 13, 13, 14, 15, 16, 17, 17, 18, 19, 19};

}  // namespace cwg2::oracle
