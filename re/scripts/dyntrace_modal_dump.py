#!/usr/bin/env python3
"""Oracle dyntrace kit (Stage 8 Wave 3) -- paused-modal, read-only lldb dump.

Attaches lldb to a RUNNING, PAUSED Cwg2.exe process under Wine (paused at a
result/turn modal -- the standing house convention: a modal-paused process is
safe to attach to because its message loop is idle, and detaching resumes it
exactly as it was), dumps a fixed set of live memory regions to a timestamped
file set, then detaches. NEVER continues the process, NEVER sets a
watchpoint -- every command issued is `memory read --outfile --binary`, the
same primitive Stage 5/6's dyntrace sessions used (battlefield.md's Round-5
note: watchpoints/continue freeze the tracee; plain bounded memory reads do
not).

Regions dumped (addresses pinned in re/annotations/globals.d/*.tsv and
re/notes/combat.md's "Dyntrace 2026-07-11" section; see the recipe doc,
docs/superpowers/plans/2026-07-31-oracle-dyntrace-recipe.md, for full
citations):

  <out>.udt_ptr.bin      4 bytes   @0x007d0fc0  g_UnitDataTable (a pointer;
                                                 the roster array itself is
                                                 heap-allocated, so this must
                                                 be read and dereferenced --
                                                 it is NOT the table address)
  <out>.udt_count.bin    4 bytes   @0x007d0bd8  g_NumUnits
  <out>.roster.bin       64*0xf8 B @deref(g_UnitDataTable)  Cwg2UnitRosterRec[64]
                                                 (stride 0xf8; first 64 records,
                                                 real count is in udt_count.bin
                                                 -- BULL1 has 43, so 64 is
                                                 headroom, not a hard scenario
                                                 cap)
  <out>.scratch.bin      0x3c B    @0x006026a0..0x006026dc  per-attack combat
                                                 scratch block (bulk-zeroed by
                                                 combat_DrlSetupCombatVariables
                                                 every attack setup; contains
                                                 g_AttackerCasualties (0x6026bc),
                                                 g_DefenderCasualties (0x6026c0),
                                                 g_AttackerGlobalMoraleChange
                                                 (0x6026c4), g_DefenderGlobal-
                                                 MoraleChange (0x6026c8))
  <out>.combo.bin        0x50 B    @0x00519e30..0x00519e80  the combo-attack
                                                 working-state block
                                                 (g_ComboDefenderUnits,
                                                 g_ComboAttackerUnit,
                                                 g_ComboDefenderCasualtyAccum,
                                                 g_ComboAttackerCasualtyAccum,
                                                 g_ComboDefenderHex/AttackerHex,
                                                 g_ComboDefenderCount/AttackerCount)
  <out>.hexattacked.bin  4 bytes   @0x00602694  g_HexBeingAttacked

  <out>.meta.json                               provenance: pid, label, wall
                                                 timestamp, resolved roster
                                                 base address, live unit count
  <out>.lldb_stdout.log                         raw lldb transcript, for
                                                 debugging a failed attach

Usage:
    python3 re/scripts/dyntrace_modal_dump.py --pid 12345 --label after-attack-3
    python3 re/scripts/dyntrace_modal_dump.py --pid 12345 --label baseline --outdir /tmp/mydumps

Finding the PID: `pgrep -fi cwg2` (or `pgrep -fi wine` if Cwg2.exe itself
doesn't show up as a separate process under this Wine build -- check both).
"""
import argparse
import datetime
import json
import os
import struct
import subprocess
import sys

# --- Pinned addresses (re/annotations/globals.d/*.tsv, re/notes/combat.md) ---
ADDR_UDT_PTR = 0x007D0FC0      # g_UnitDataTable (void*, needs deref)
ADDR_UDT_COUNT = 0x007D0BD8    # g_NumUnits
ROSTER_STRIDE = 0xF8
ROSTER_MAX_RECORDS = 64        # headroom over BULL1's 43; see module docstring

ADDR_SCRATCH_LO = 0x006026A0
ADDR_SCRATCH_HI = 0x006026DC   # combat_DrlSetupCombatVariables bulk-zero span

ADDR_COMBO_LO = 0x00519E30
ADDR_COMBO_HI = 0x00519E80

ADDR_HEX_BEING_ATTACKED = 0x00602694


def _read_cmd(out_prefix, name, lo, hi):
    return (
        "memory read --outfile %s.%s.bin --binary --force -- 0x%x 0x%x"
        % (out_prefix, name, lo, hi)
    )


def build_phase1_script(out_prefix):
    """Phase 1: read ONLY the two 4-byte globals (pointer + count), detach.
    Every address is a literal -- lldb's expression evaluator is never
    involved (its backtick pointer-arithmetic syntax rejects `void* + N`
    against this Wine target: "invalid end address expression", observed
    2026-07-31 baseline run -- hence the two-phase design)."""
    cmds = [
        _read_cmd(out_prefix, "udt_ptr", ADDR_UDT_PTR, ADDR_UDT_PTR + 4),
        _read_cmd(out_prefix, "udt_count", ADDR_UDT_COUNT, ADDR_UDT_COUNT + 4),
        "detach",
        "quit",
    ]
    return "\n".join(cmds) + "\n"


def build_phase2_script(out_prefix, roster_base):
    """Phase 2: re-attach and read everything at LITERAL addresses, the
    roster base having been parsed host-side from phase 1's udt_ptr dump."""
    cmds = [
        _read_cmd(out_prefix, "roster", roster_base,
                  roster_base + ROSTER_MAX_RECORDS * ROSTER_STRIDE),
        _read_cmd(out_prefix, "scratch", ADDR_SCRATCH_LO, ADDR_SCRATCH_HI),
        _read_cmd(out_prefix, "combo", ADDR_COMBO_LO, ADDR_COMBO_HI),
        _read_cmd(out_prefix, "hexattacked", ADDR_HEX_BEING_ATTACKED,
                  ADDR_HEX_BEING_ATTACKED + 4),
        "detach",
        "quit",
    ]
    return "\n".join(cmds) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                  formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pid", type=int, required=True,
                    help="PID of the paused Cwg2.exe (or wine-preloader) process")
    ap.add_argument("--label", required=True,
                    help='baked into the output filenames, e.g. "after-attack-3"')
    ap.add_argument("--outdir", default=None,
                    help="default: re/extracted/dyntrace-oracle-w3/ (gitignored)")
    ap.add_argument("--lldb", default="lldb", help="path to the lldb binary")
    args = ap.parse_args()

    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    outdir = args.outdir or os.path.join(repo_root, "re", "extracted", "dyntrace-oracle-w3")
    os.makedirs(outdir, exist_ok=True)

    safe_label = "".join(c if (c.isalnum() or c in "-_") else "-" for c in args.label)
    timestamp = datetime.datetime.now().strftime("%Y%m%dT%H%M%S")
    prefix = "%s_%s" % (timestamp, safe_label)
    out_prefix = os.path.join(outdir, prefix)

    log_path = out_prefix + ".lldb_stdout.log"

    def run_lldb(phase_name, script_text):
        script_path = "%s.lldb_cmds_%s.txt" % (out_prefix, phase_name)
        with open(script_path, "w") as f:
            f.write(script_text)
        lldb_cmd = [args.lldb, "--batch", "-p", str(args.pid), "-s", script_path]
        print("Attaching lldb to PID %d (%s, read-only, bounded) ..."
              % (args.pid, phase_name))
        proc = subprocess.run(lldb_cmd, capture_output=True, text=True, timeout=60)
        with open(log_path, "a") as f:
            f.write("$ %s\n\n--- stdout (%s) ---\n" % (" ".join(lldb_cmd), phase_name))
            f.write(proc.stdout)
            f.write("\n--- stderr (%s) ---\n" % phase_name)
            f.write(proc.stderr)

    def check_files(names):
        expected = ["%s.%s.bin" % (out_prefix, n) for n in names]
        missing = [p for p in expected
                   if not os.path.exists(p) or os.path.getsize(p) == 0]
        if missing:
            print("ERROR: lldb did not produce all expected files. See %s"
                  % log_path, file=sys.stderr)
            for p in missing:
                print("  missing/empty: %s" % p, file=sys.stderr)
            sys.exit(1)

    # Phase 1: pointer + count only (literal addresses).
    run_lldb("phase1", build_phase1_script(out_prefix))
    check_files(["udt_ptr", "udt_count"])

    with open(out_prefix + ".udt_ptr.bin", "rb") as f:
        roster_base = struct.unpack("<I", f.read(4))[0]
    with open(out_prefix + ".udt_count.bin", "rb") as f:
        unit_count = struct.unpack("<i", f.read(4))[0]

    if roster_base == 0:
        print("ERROR: g_UnitDataTable is NULL -- no scenario loaded yet? "
              "Load the battle first, then dump.", file=sys.stderr)
        sys.exit(1)

    # Phase 2: everything else, at literal addresses computed host-side.
    run_lldb("phase2", build_phase2_script(out_prefix, roster_base))
    check_files(["roster", "scratch", "combo", "hexattacked"])

    meta = {
        "pid": args.pid,
        "label": args.label,
        "timestamp": timestamp,
        "roster_base": "0x%08x" % roster_base,
        "unit_count": unit_count,
        "roster_records_dumped": ROSTER_MAX_RECORDS,
        "roster_stride": "0x%x" % ROSTER_STRIDE,
        "files": {
            "roster": os.path.basename(out_prefix + ".roster.bin"),
            "scratch": os.path.basename(out_prefix + ".scratch.bin"),
            "combo": os.path.basename(out_prefix + ".combo.bin"),
            "hexattacked": os.path.basename(out_prefix + ".hexattacked.bin"),
        },
    }
    meta_path = out_prefix + ".meta.json"
    with open(meta_path, "w") as f:
        json.dump(meta, f, indent=2)
        f.write("\n")

    print("OK. roster_base=0x%08x unit_count=%d" % (roster_base, unit_count))
    print("Wrote: %s.{roster,scratch,combo,hexattacked}.bin, %s"
          % (prefix, os.path.basename(meta_path)))
    print("Directory: %s" % outdir)


if __name__ == "__main__":
    main()
