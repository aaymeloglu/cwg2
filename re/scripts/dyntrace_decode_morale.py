#!/usr/bin/env python3
"""Oracle dyntrace kit (Stage 8 Wave 3) -- decode a morale/strength trajectory.

Reads the `.roster.bin` (+ sibling `.scratch.bin`/`.combo.bin`) file sets that
`dyntrace_modal_dump.py` produces (or the older Stage 6 `roster.bin`/
`roster_post.bin` raw dumps, same 0xf8-stride format) and prints one unit's
field-by-field trajectory across however many dumps are given, in
chronological order. Built to localize the break-speed discrepancy (original
breaks a unit in ~5 attacks; the port's formulas need ~29) by showing exactly
which roster field(s) move, and by how much, per real attack.

Cwg2UnitRosterRec field offsets (stride 0xf8) -- see re/types.h and re/notes/
combat.md's "Dyntrace 2026-07-11" section for full evidence/citations:

    id                @0x00  int32
    leaderIdx         @0x6c  uint16   (combat.md: "leaderIdx field, +0x6c")
    stat7..stat11     @0x74/0x78/0x7c/0x84/0x88  int32  (.UDT cols 7-11;
                       43/43 exact match, combat.md Dyntrace section)
    currentHex        @0x8c  int32
    placementCol/Row  @0x90/0x94  int32
    placementGate     @0x98  int32  (==0 => hex occupied)
    supply            @0x9c  int32
    movePoints        @0xa0  int32
    attackedFromDir   @0xa4..0xa9  6 raw bytes (one per hex direction 0-5)
    shard_a8          @0xa8  int32  (OPEN -- combat.md flags this overlaps the
                       attackedFromDir span by one byte, "near-miss", not a
                       cleanly separate field; printed for completeness)
    outcome           @0xac  int32  (0=active, 2=routed, 3=killed, 5=destroyed
                       -- orders.md's 'Y'/'B' Rally-command rows; the ONLY
                       writer of +0xac==0 is a successful Rally)
    formation         @0xb0  int32
    side              @0xb4  int32  (0=Confederate)
    origMen           @0xb8  int32  (static authorized strength; .UDT col 21)
    strength          @0xbc  int32  (current, casualty-mutable; .UDT col 20 --
                       THE break-speed field: watch this column)
    shard_cc          @0xcc  int32  (per-turn-cleared scratch, orders.md
                       Sec.5c: "zeroes ... +0xcc, +0xa4..+0xa9")
    dugInFlags        @0xd0  int32  (!=0 test)
    shard_d4          @0xd4  int32  (OPEN combat-state shard)
    shard_d8          @0xd8  int32  (OPEN combat-state shard, signed; small
                       value space seen so far: {-2, 0, 8})

Modal/scratch globals (per-dump, not per-unit):
    scratch.bin (0x6026a0..0x6026dc, relative offsets shown):
        g_AttackerCasualties          @rel 0x1c
        g_DefenderCasualties          @rel 0x20
        g_AttackerGlobalMoraleChange  @rel 0x24
        g_DefenderGlobalMoraleChange  @rel 0x28
    combo.bin (0x519e30..0x519e80, relative offsets shown):
        g_ComboDefenderUnits[0]        @rel 0x00
        g_ComboAttackerUnit            @rel 0x08
        g_ComboDefenderCasualtyAccum[0]@rel 0x20
        g_ComboAttackerCasualtyAccum   @rel 0x28
        g_ComboDefenderHex             @rel 0x40
        g_ComboAttackerHex             @rel 0x44
        g_ComboDefenderCount           @rel 0x48
        g_ComboAttackerCount           @rel 0x4c
    hexattacked.bin: g_HexBeingAttacked, 4 bytes, whole file.

Usage:
    python3 re/scripts/dyntrace_decode_morale.py --unit 2021 \\
        re/extracted/dyntrace-oracle-w3/*.roster.bin

    python3 re/scripts/dyntrace_decode_morale.py --unit 2021 --udt \\
        iso/CWG2DATA/SCENARIO/HARDEE1.UDT re/extracted/dyntrace-oracle-w3/*.roster.bin

    python3 re/scripts/dyntrace_decode_morale.py --self-test
"""
import argparse
import glob
import os
import struct
import sys

STRIDE = 0xF8

FIELDS = [
    # (label, offset, size, signed, is_bytes)
    ("id",              0x00, 4, True,  False),
    ("leaderIdx",       0x6c, 2, False, False),
    ("stat7",           0x74, 4, True,  False),
    ("stat8",           0x78, 4, True,  False),
    ("stat9",           0x7c, 4, True,  False),
    ("stat10",          0x84, 4, True,  False),
    ("stat11",          0x88, 4, True,  False),
    ("currentHex",      0x8c, 4, True,  False),
    ("placementCol",    0x90, 4, True,  False),
    ("placementRow",    0x94, 4, True,  False),
    ("placementGate",   0x98, 4, True,  False),
    ("supply",          0x9c, 4, True,  False),
    ("movePoints",      0xa0, 4, True,  False),
    ("attackedFromDir", 0xa4, 6, False, True),
    ("shard_a8",        0xa8, 4, True,  False),
    ("outcome",         0xac, 4, True,  False),
    ("formation",       0xb0, 4, True,  False),
    ("side",            0xb4, 4, True,  False),
    ("origMen",         0xb8, 4, True,  False),
    ("strength",        0xbc, 4, True,  False),
    ("shard_cc",        0xcc, 4, True,  False),
    ("dugInFlags",      0xd0, 4, True,  False),
    ("shard_d4",        0xd4, 4, True,  False),
    ("shard_d8",        0xd8, 4, True,  False),
]

OUTCOME_NAMES = {0: "active", 2: "routed", 3: "killed", 5: "destroyed"}

SCRATCH_BASE = 0x006026A0
SCRATCH_FIELDS = [
    ("g_AttackerCasualties",         0x1c, 4),
    ("g_DefenderCasualties",         0x20, 4),
    ("g_AttackerGlobalMoraleChange", 0x24, 4),
    ("g_DefenderGlobalMoraleChange", 0x28, 4),
]

COMBO_BASE = 0x00519E30
COMBO_FIELDS = [
    ("g_ComboDefenderUnits[0]",         0x00, 4),
    ("g_ComboAttackerUnit",             0x08, 4),
    ("g_ComboDefenderCasualtyAccum[0]", 0x20, 4),
    ("g_ComboAttackerCasualtyAccum",    0x28, 4),
    ("g_ComboDefenderHex",              0x40, 4),
    ("g_ComboAttackerHex",              0x44, 4),
    ("g_ComboDefenderCount",            0x48, 4),
    ("g_ComboAttackerCount",            0x4c, 4),
]


def decode_record(buf, offset):
    rec = buf[offset:offset + STRIDE]
    out = {}
    for label, off, size, signed, is_bytes in FIELDS:
        chunk = rec[off:off + size]
        if is_bytes:
            out[label] = list(chunk)
        elif size == 2:
            out[label] = struct.unpack_from("<H" if not signed else "<h", chunk)[0]
        elif size == 4:
            out[label] = struct.unpack_from("<i" if signed else "<I", chunk)[0]
        else:
            raise AssertionError("unhandled field size %d" % size)
    return out


def find_unit_records(roster_path, unit_id):
    """Return decoded record dict for unit_id in this roster.bin, or None."""
    buf = open(roster_path, "rb").read()
    n = len(buf) // STRIDE
    for i in range(n):
        rec = decode_record(buf, i * STRIDE)
        if rec["id"] == unit_id:
            return rec
    return None


def decode_block(path, base, field_table):
    if not path or not os.path.exists(path):
        return None
    buf = open(path, "rb").read()
    out = {}
    for label, rel, size in field_table:
        out[label] = struct.unpack_from("<i", buf, rel)[0]
    return out


def sibling(roster_path, suffix):
    """roster.bin -> matching .scratch.bin/.combo.bin/etc, same dump prefix."""
    if roster_path.endswith(".roster.bin"):
        return roster_path[: -len(".roster.bin")] + suffix
    return None


def resolve_unit_id(args):
    if args.unit is not None:
        return args.unit
    if args.name and args.udt:
        needle = args.name.lower()
        for line in open(args.udt, encoding="latin-1", errors="replace"):
            f = line.rstrip("\n").split("\t")
            if len(f) < 3 or not f[0].strip().isdigit():
                continue
            if needle in f[2].strip().lower():
                return int(f[0])
        raise SystemExit("no unit matching name %r found in %s" % (args.name, args.udt))
    raise SystemExit("must pass --unit ID, or --name SUBSTR together with --udt PATH")


def label_for(path):
    base = os.path.basename(path)
    for suffix in (".roster.bin",):
        if base.endswith(suffix):
            return base[: -len(suffix)]
    return base


def print_trajectory(unit_id, roster_paths):
    roster_paths = sorted(roster_paths)
    columns = []
    for path in roster_paths:
        rec = find_unit_records(path, unit_id)
        if rec is None:
            print("  (unit %d not found in %s)" % (unit_id, path), file=sys.stderr)
            continue
        columns.append((label_for(path), rec, path))

    if not columns:
        raise SystemExit("unit %d not found in any given dump" % unit_id)

    print("=== Unit %d trajectory across %d dump(s) ===" % (unit_id, len(columns)))
    header = "%-18s" % "field"
    for label, _, _ in columns:
        header += " | %-20s" % label[:20]
    print(header)
    print("-" * len(header))

    for field_label, _, _, _, is_bytes in FIELDS:
        if field_label == "id":
            continue
        row = "%-18s" % field_label
        for _, rec, _ in columns:
            v = rec[field_label]
            if field_label == "outcome":
                v = "%d(%s)" % (v, OUTCOME_NAMES.get(v, "?"))
            elif is_bytes:
                v = ",".join(str(b) for b in v)
            row += " | %-20s" % str(v)
        print(row)

    print()
    print("=== Modal/scratch globals per dump (if captured alongside this roster) ===")
    for label, _, path in columns:
        scratch_path = sibling(path, ".scratch.bin")
        combo_path = sibling(path, ".combo.bin")
        scratch = decode_block(scratch_path, SCRATCH_BASE, SCRATCH_FIELDS)
        combo = decode_block(combo_path, COMBO_BASE, COMBO_FIELDS)
        print("-- %s --" % label)
        if scratch is None and combo is None:
            print("   (no scratch/combo files alongside this roster dump)")
            continue
        if scratch:
            for k, v in scratch.items():
                print("   %-32s = %d" % (k, v))
        if combo:
            for k, v in combo.items():
                print("   %-32s = %d" % (k, v))


SELF_TEST_DIR = os.path.join(
    os.path.dirname(__file__), "..", "extracted", "dyntrace-2026-07-11"
)


def self_test():
    """Validate this decoder against the Stage 6 (2026-07-11) dyntrace corpus:
    Radford's CavBde (id 1013) attacked Boone's Sharpshooters (id 2006).
    Known-good values are the ones re/notes/combat.md's Dyntrace section and
    re/types.h already document from that session (independently, by hand);
    this asserts the decoder reproduces them byte-for-byte."""
    pre = os.path.join(SELF_TEST_DIR, "roster.bin")
    post = os.path.join(SELF_TEST_DIR, "roster_post.bin")
    if not (os.path.exists(pre) and os.path.exists(post)):
        print("SKIP: %s not present locally (gitignored corpus) -- "
              "self-test needs Andy's machine, not CI." % SELF_TEST_DIR)
        return 0

    boone_pre = find_unit_records(pre, 2006)
    boone_post = find_unit_records(post, 2006)
    radford_pre = find_unit_records(pre, 1013)
    radford_post = find_unit_records(post, 1013)

    checks = [
        ("Boone origMen unchanged", boone_pre["origMen"] == boone_post["origMen"]),
        ("Boone strength 117->112",
         boone_pre["strength"] == 117 and boone_post["strength"] == 112),
        ("Boone dugInFlags 1->0",
         boone_pre["dugInFlags"] == 1 and boone_post["dugInFlags"] == 0),
        ("Boone shard_a8 0->1",
         boone_pre["shard_a8"] == 0 and boone_post["shard_a8"] == 1),
        ("Boone shard_d4 0->4",
         boone_pre["shard_d4"] == 0 and boone_post["shard_d4"] == 4),
        ("Radford strength 676->646",
         radford_pre["strength"] == 676 and radford_post["strength"] == 646),
        ("Radford shard_d4 0->3",
         radford_pre["shard_d4"] == 0 and radford_post["shard_d4"] == 3),
        ("Radford shard_d8 0->-2",
         radford_pre["shard_d8"] == 0 and radford_post["shard_d8"] == -2),
    ]

    failed = 0
    for name, ok in checks:
        print("%s  %s" % ("PASS" if ok else "FAIL", name))
        if not ok:
            failed += 1

    if failed:
        print("\nSELF-TEST FAILED (%d/%d checks failed)" % (failed, len(checks)))
        return 1
    print("\nSELF-TEST PASSED (%d/%d checks)" % (len(checks), len(checks)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                  formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dumps", nargs="*", help="*.roster.bin files (or glob patterns)")
    ap.add_argument("--unit", type=int, default=None, help="roster unit id, e.g. 2021")
    ap.add_argument("--name", default=None, help="substring match on .UDT unit name")
    ap.add_argument("--udt", default=None, help=".UDT file for --name lookup")
    ap.add_argument("--self-test", action="store_true",
                    help="validate against the Stage 6 2026-07-11 dyntrace corpus")
    args = ap.parse_args()

    if args.self_test:
        sys.exit(self_test())

    paths = []
    for pattern in args.dumps:
        matched = glob.glob(pattern)
        paths.extend(matched if matched else [pattern])
    if not paths:
        ap.error("no dump files given (and --self-test not set)")

    unit_id = resolve_unit_id(args)
    print_trajectory(unit_id, paths)


if __name__ == "__main__":
    main()
