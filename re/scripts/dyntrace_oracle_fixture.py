#!/usr/bin/env python3
"""Stage 16 T2a: generate engine/tests/melee_oracle_fixture.h from the owner's 2026-07-31 dumps.

usage (from the repo root):
  python3 re/scripts/dyntrace_oracle_fixture.py > engine/tests/melee_oracle_fixture.h
  python3 re/scripts/dyntrace_oracle_fixture.py --check engine/tests/melee_oracle_fixture.h
(--check exits 1 unless the file equals the generated header byte for byte; test_dyntrace_oracle_fixture.py
runs it with the other script tests.)

Inputs: re/dumps/dyntrace-oracle-w3/ (the after-attack-1..5 roster and combo dumps of
dyntrace_modal_dump.py's 2026-07-31 HARDEE1 session, committed with the owner's standing permission for
dump-derived artifacts). The arithmetic below is the oracle fit's (Stage 16 evidence oracle-fit/fit.py and
rng0.py, folded in here): orgStr 00475180, severity 00462700, casualties 00462a60, hot-lead N
004674e0/00467640, terrain N 00466870/00466730, and the roller 00466b80 (srand(0) at 466cb3, the MSVC LCG,
count rand % 100 < p). The terrain columns and cover values are the port's terrainEffectSum on the HARDEE1
map at the dump hexes (recorded by the fit; re/notes/combat.md "Stage 16 T2a").

Every decrement row's before/after is DERIVED (chained with f(N)); the script asserts each chain starts at the
before-dump value (a3's defender: the inferred start) and ends at the after-dump value, and that the derived
men losses equal the combo block's accumulators. The test's f(N) check re-asserts the same from the header.
"""
import glob, os, struct, sys

DUMPDIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dumps", "dyntrace-oracle-w3")


def lcg_draws(n, seed=0):
    """004df000 after srand(seed): seed = seed * 0x343fd + 0x269ec3, return (seed >> 16) & 0x7fff."""
    out = []
    for _ in range(n):
        seed = (seed * 0x343FD + 0x269EC3) & 0xFFFFFFFF
        out.append((seed >> 16) & 0x7FFF)
    return out


S = lcg_draws(64)


def f(n, p=65):
    """00466b80's return: successes rand() % 100 < p among the first n draws after srand(0)."""
    return sum(1 for x in S[:n] if x % 100 < p)


def rnd(x):  # 00475250: +-0.5 then truncate
    return int(x + 0.5) if x >= 0 else -int(-x + 0.5)


def g(x):
    return (x + (100.0 - x) * 0.25) * 0.01


def orgstr(s7, s8, men):  # 00475180
    r = rnd(g(s8) * g(s7) * men)
    return 1 if (men > 0 and r < 1) else r


def severity(victim, shooter, amount, victim_outcome, cover):
    """00462700 for two class-1 infantry with Range 0 weapons, [0x4ec18c] != 3 (L20 = 1.0)."""
    cover = min(cover, 10)
    sev1 = (amount - cover * 8.0 * 0.01 * amount) / (4.0 - (10000.0 - amount) * 0.0001 * 3.0) * 0.0001
    scale = min((orgstr(*shooter) / orgstr(*victim) + 2.0) * 0.25, 3.0)
    sev = scale * sev1
    if victim_outcome == 1:
        sev *= 1.25
    if victim_outcome == 2:
        sev *= 1.5
    return min(sev, 0.5)


def killed(victim, sev):  # 00462a60
    k = rnd(orgstr(*victim) * sev)
    return 1 if (k == 0 and orgstr(*victim) > 1) else k


def hotlead_N(sev, boost):  # 004674e0 (x 3.0) / 00467640 (x 1.5)
    x = sev * 100.0
    pct = x / (4.0 - (50.0 - x) * 0.02 * 3.0)
    nh, no = rnd(pct * 3.0), rnd(pct * 1.5)
    return (nh + boost if nh > 0 else 0), (no + boost if no > 0 else 0)


def terr_N(col, boost):  # 00466870 / 00466730
    n = abs(rnd(col * 0.5))
    return n + boost if n > 0 else 0

STRIDE, UNITS = 0xF8, 49
COUNTER_IDS = [2021, 1010, 1009, 1013]  # a2-a5's participants (the combo blocks); a1's battery is 1018
LABELS = ["after-attack-1", "after-attack-2", "after-attack-3", "after-attack-4", "after-attack-5"]
P = 65          # Beginner: 00466b80 466bc9..466bd5 ([0x5f3df8] = 0 -> ebx = 0x41)
BOOST = 0       # day phase on both turns (00466610 -> 0), oracle-fit F1
PARTICIPANTS = [2021, 1010, 1009, 1013]
# Terrain (O, H) columns and natural cover at each participant's attack hex (fit-out.txt "terrain:" lines).
ATT_COLS = {1010: (1, 2), 1009: (1, 3), 1013: (1, 2)}   # O-Attack, H-Attack
ATT_COVER = {1010: 0, 1009: 3, 1013: 0}
DEF_COLS, DEF_COVER = (3, 7), 1                        # 2021 at 6959: O-Defend, H-Defend; natural cover
# a3's inferred start for 2021 (oracle-fit F3, fit-a3-search.txt: the unique exact solution). NOT ESTABLISHED.
A3_START = {"stat7": 72, "stat8": 60, "men": 896}


def load(label):
    path = glob.glob(os.path.join(DUMPDIR, "20260731T1*_%s.roster.bin" % label))
    assert len(path) == 1, (label, path)
    roster = open(path[0], "rb").read()
    combo = open(path[0].replace(".roster.bin", ".combo.bin"), "rb").read()
    return roster, struct.unpack_from("<%di" % (len(combo) // 4), combo)


def dw(rec, off):
    return struct.unpack_from("<i", rec, off)[0]


def units_of(roster):
    out = {}
    for i in range(UNITS):
        r = roster[i * STRIDE:(i + 1) * STRIDE]
        u = dict(idx=i, id=dw(r, 0x00), leaderIdx=dw(r, 0x6C) & 0xFFFF, stat7=dw(r, 0x74), stat8=dw(r, 0x78),
                 stat9=dw(r, 0x7C), stat10=dw(r, 0x84), stat11=dw(r, 0x88), hex=dw(r, 0x8C), supply=dw(r, 0x9C),
                 attackedFrom=[r[0xA4 + k] != 0 for k in range(6)], outcome=dw(r, 0xAC), formation=dw(r, 0xB0),
                 side=dw(r, 0xB4), men=dw(r, 0xBC), defenses=dw(r, 0xCC), dugIn=dw(r, 0xD0),
                 combatCounter=dw(r, 0xD4), history=dw(r, 0xD8))
        out[u["id"]] = u
    return out


DUMPS = {lab: load(lab) for lab in LABELS}
UNITS_BY = {lab: units_of(DUMPS[lab][0]) for lab in LABELS}
ID_OF_IDX = {lab: {u["idx"]: u["id"] for u in UNITS_BY[lab].values()} for lab in LABELS}


def combo_of(lab):
    w = DUMPS[lab][1]
    ndef, natt = w[18], w[19]
    ids = lambda base, n: [ID_OF_IDX[lab][w[base + k]] if k < n else -1 for k in range(2)]
    return dict(defender=ids(0, ndef), attacker=ids(2, natt), slot=list(w[4:8]), menLost=list(w[8:12]),
                firePower=list(w[12:15]), defHex=w[16], attHex=w[17], ndef=ndef, natt=natt)


COMBO = {lab: combo_of(lab) for lab in LABELS[1:]}


def decrement_rows():
    """0048aba0 exchange 1 in call order (T2a pins): hot-lead A0 (48aefc health, 48af14 org), terrain D kind 3
    (48afb4 health, 48afc1 org), hot-lead D (48b208, 48b21d), terrain A0 kind 4 (48b2c6, 48b2d6); a5 adds the
    00498be0 found branch (498f6d 004671a0 stat8, 498f79 00467340 stat7)."""
    rows = []
    for k in range(1, 5):
        before, after = LABELS[k - 1], LABELS[k]
        c = COMBO[after]
        aid, did = c["attacker"][0], c["defender"][0]
        a0, a1 = UNITS_BY[before][aid], UNITS_BY[after][aid]
        d0, d1 = dict(UNITS_BY[before][did]), UNITS_BY[after][did]
        if k == 2:
            d0.update(A3_START)
        A = dict(stat7=a0["stat7"], stat8=a0["stat8"], men=a0["men"])
        D = dict(stat7=d0["stat7"], stat8=d0["stat8"], men=d0["men"])
        DO0, AO = c["slot"][0], c["slot"][2]
        DF, AF = c["firePower"][0], c["firePower"][2]
        tup = lambda u: (u["stat7"], u["stat8"], u["men"])

        def call(unit, uid, source, kind, stat, n, sev=0.0):
            key = "stat%d" % stat
            b = unit[key]
            unit[key] = max(1, b - f(n, P))
            rows.append((k + 1, uid, source, kind, stat, n, b, unit[key], sev))

        amtD = DF if DO0 == 0 else rnd(DF * 0.25)
        sA = severity(tup(A), tup(D), amtD, AO, ATT_COVER[aid])
        lostA = killed(tup(A), sA)
        A["men"] -= lostA
        nh, no = hotlead_N(sA, BOOST)
        call(A, aid, "kHotLead", 4, 8, nh, sA)
        call(A, aid, "kHotLead", 4, 7, no, sA)
        call(D, did, "kTerrain", 3, 8, terr_N(DEF_COLS[1], BOOST))
        call(D, did, "kTerrain", 3, 7, terr_N(DEF_COLS[0], BOOST))
        amtA = AF if DO0 == 0 else rnd(AF * 0.5)
        sD = severity(tup(D), tup(A), amtA, DO0, DEF_COVER)
        lostD = killed(tup(D), sD)
        D["men"] -= lostD
        nh, no = hotlead_N(sD, BOOST)
        call(D, did, "kHotLead", 3, 8, nh, sD)
        call(D, did, "kHotLead", 3, 7, no, sD)
        call(A, aid, "kTerrain", 4, 8, terr_N(ATT_COLS[aid][1], BOOST))
        call(A, aid, "kTerrain", 4, 7, terr_N(ATT_COLS[aid][0], BOOST))
        if DO0 == 1:  # 00498be0 found branch: N = round((|H/O-Defend| + boost) * 0.5)
            call(D, did, "kFoundBranch", 5, 8, rnd((abs(DEF_COLS[1]) + BOOST) * 0.5))
            call(D, did, "kFoundBranch", 5, 7, rnd((abs(DEF_COLS[0]) + BOOST) * 0.5))
        # Self-checks against the dumps (the arithmetic of oracle-fit F2/F4).
        assert (lostA, lostD) == (c["menLost"][2], c["menLost"][0]), (k + 1, lostA, lostD, c["menLost"])
        for unit, post in ((A, a1), (D, d1)):
            for key in ("stat7", "stat8", "men"):
                assert unit[key] == post[key], (k + 1, key, unit[key], post[key])
    return rows


def unit_row(lab, u, comment=""):
    af = ", ".join("true" if b else "false" for b in u["attackedFrom"])
    return ('    {"%s", %d, %d, %d, %d, %d, %d, %d, %d, %d, %s, %d, %d, %d,\n     {%s}, %d, %d},%s' % (
        lab, u["id"], u["men"], u["stat7"], u["stat8"], u["stat9"], u["stat10"], u["stat11"], u["supply"],
        u["formation"], "true" if u["dugIn"] else "false", u["hex"], u["outcome"], u["leaderIdx"], af,
        u["defenses"], u["history"], comment))


def board_rows():
    """Every unit's hex at the instant of a2..a5: the combo block's hexes for the two participants, the attack's
    after-dump for everyone else (moves inside a window happen before its attack: a2 1009/1011-1013 and the
    attacker 1010, a3 the whole Union half, a5 1010 6960 -> 6860)."""
    out = []
    for uid in sorted(UNITS_BY[LABELS[0]]):
        hexes = []
        for k in range(1, 5):
            c = COMBO[LABELS[k]]
            if uid == c["attacker"][0]:
                hexes.append(c["attHex"])
            elif uid == c["defender"][0]:
                hexes.append(c["defHex"])
            else:
                hexes.append(UNITS_BY[LABELS[k]][uid]["hex"])
        out.append("    {%d, {%s}}," % (uid, ", ".join(str(h) for h in hexes)))
    return out


def header():
    L = []
    A = L.append
    A("""#pragma once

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
inline constexpr OracleUnitRow kOracleUnits[] = {""")
    for lab in LABELS:
        A("    // %s" % lab)
        for uid in PARTICIPANTS:
            A(unit_row(lab, UNITS_BY[lab][uid]))
    A("};")
    a2 = dict(UNITS_BY[LABELS[1]][2021])
    a2.update(A3_START)
    a2["attackedFrom"] = [False] * 6  # cleared at the turn boundary (F1: byte 3 cleared in the a3 dump)
    a2["defenses"] = 0                # +0xcc cleared at the turn boundary (F1: 1 -> 0 -> 1 across a3)
    a2["history"] = UNITS_BY[LABELS[2]][2021]["history"] - 2  # +0xd8: 12 after a3 minus a3's own +2
    A("""
// a3's start for 2021, INFERRED (NOT ESTABLISHED). stat7 72 / stat8 60 / men 896 is the UNIQUE exact
// solution of the a3 replay (oracle-fit fit-a3-search.txt): the after-attack-2 dump (67/55) plus +5/+5
// gained at the turn boundary. +5 = f(7, 65) is the deterministic Rest gain the resting Confederate units
// (side 0) show -- a cross-side analogy; the mechanism for 2021 is open (T2b T-pin: the auto-Rest sweep
// 004c00b0 via 004c0070, or the settling pair; the dumps show no resupply: supply stays 7). historyStat 10
// is inferred: each defence adds +2 to +0xd8 (a2 0 -> 2, a4 12 -> 14) and 2021 reads 12 after a3, so 12 - 2
// (it matters: CR 0x1d at 48ade4 refreshes the defender's stat9 with round(0.2 * h) before 00464330).
// stat9 63 is the after-attack-2 value and known STALE: the boundary refreshed stat9 roster-wide; the
// value at a3's start is unknown. attackedFrom and defensesThisTurn are the turn reset's (004c0970) zeros,
// read off the after-attack-3 dump (byte 3 cleared, +0xcc 1 -> 0 -> 1).""")
    A("inline constexpr OracleUnitRow kA3InferredStart =\n    " + unit_row("inferred-a3-start", a2).strip()[:-1].replace("\n     ", "\n        ") + ";")
    A("""
// Roster +0xd4, the combat counter (#140), of a1-a5's participants in every dump (Stage 41). HARDEE1.UDT's
// f26 seeds are all 0, and nothing resets the counter, so a3's inferred start for 2021 keeps its
// after-attack-2 value. a1 (0048e740): the battery 1018 +1, 2021 0.
struct OracleCounterRow {
    const char* dump;
    int rosterId;
    int combatCounter;
};
inline constexpr OracleCounterRow kOracleCombatCounter[] = {""")
    for lab in LABELS:
        for uid in COUNTER_IDS + ([1018] if lab == "after-attack-1" else []):
            A('    {"%s", %d, %d},' % (lab, uid, UNITS_BY[lab][uid]["combatCounter"]))
    A("};")
    A("""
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
inline constexpr OracleComboRow kOracleCombos[] = {""")
    for lab in LABELS[1:]:
        c = COMBO[lab]
        j = lambda v: ", ".join(str(x) for x in v)
        A('    {"%s", {%s}, {%s}, {%s}, {%s}, {%s}, %d, %d, %d, %d},' % (
            lab, j(c["defender"]), j(c["attacker"]), j(c["slot"]), j(c["menLost"]), j(c["firePower"]),
            c["defHex"], c["attHex"], c["ndef"], c["natt"]))
    A("""};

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
inline constexpr OracleBoardRow kOracleBoard[] = {""")
    L.extend(board_rows())
    A("""};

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
inline constexpr OracleDecrementRow kOracleDecrements[] = {""")
    for (att, uid, src, kind, stat, n, b, a, sev) in decrement_rows():
        A("    {%d, %d, DecrementSource::%s, %d, %d, %d, %d, %d, %s}," % (
            att, uid, src, kind, stat, n, b, a, ("%.8f" % sev) if sev else "0.0"))
    A("};")
    fn = [f(n, P) for n in range(31)]
    A("""
// f(N, 65) for N = 0..30: 00466b80's return when it reseeds srand(0) (466cb3) and counts rand() % 100 < 65
// over N draws of the MSVC LCG (seed * 0x343fd + 0x269ec3, (seed >> 16) & 0x7fff) -- oracle-fit
// rng0-table.txt. The one f table of the tests (T2b's roller test compares against it).
inline constexpr std::array<int, 31> kOracleF65 = {\n    @F65@};

}  // namespace cwg2::oracle""".replace("@F65@", ", ".join(str(x) for x in fn)))
    return "\n".join(L) + "\n"


if __name__ == "__main__":
    text = header()
    if len(sys.argv) == 3 and sys.argv[1] == "--check":
        same = open(sys.argv[2]).read() == text
        print("fixture matches the dumps" if same else "FIXTURE DIFFERS from the generated text")
        sys.exit(0 if same else 1)
    sys.stdout.write(text)
