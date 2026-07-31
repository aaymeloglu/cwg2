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


def build_lldb_script(out_prefix):
    """Return the lldb batch-command text for one dump. Every command is a
    read-only `memory read`; the only other commands are `detach`/`quit`."""
    cmds = []

    def read(name, lo, hi):
        cmds.append(
            "memory read --outfile %s.%s.bin --binary --force -- 0x%x 0x%x"
            % (out_prefix, name, lo, hi)
        )

    read("udt_ptr", ADDR_UDT_PTR, ADDR_UDT_PTR + 4)
    read("udt_count", ADDR_UDT_COUNT, ADDR_UDT_COUNT + 4)
    # Roster table: address is the DEREFERENCED pointer, evaluated in-process
    # by lldb's expression parser (a pointer-dereference read, not a JIT call
    # into the target -- still read-only in every sense that matters here).
    cmds.append(
        "memory read --outfile %s.roster.bin --binary --force -- "
        "`*(void **)0x%x` `*(void **)0x%x + %d*0x%x`"
        % (out_prefix, ADDR_UDT_PTR, ADDR_UDT_PTR, ROSTER_MAX_RECORDS, ROSTER_STRIDE)
    )
    read("scratch", ADDR_SCRATCH_LO, ADDR_SCRATCH_HI)
    read("combo", ADDR_COMBO_LO, ADDR_COMBO_HI)
    read("hexattacked", ADDR_HEX_BEING_ATTACKED, ADDR_HEX_BEING_ATTACKED + 4)

    cmds.append("detach")
    cmds.append("quit")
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

    script_text = build_lldb_script(out_prefix)
    script_path = out_prefix + ".lldb_cmds.txt"
    with open(script_path, "w") as f:
        f.write(script_text)

    lldb_cmd = [args.lldb, "--batch", "-p", str(args.pid), "-s", script_path]
    print("Attaching lldb to PID %d (read-only, bounded) ..." % args.pid)
    proc = subprocess.run(lldb_cmd, capture_output=True, text=True, timeout=60)

    log_path = out_prefix + ".lldb_stdout.log"
    with open(log_path, "w") as f:
        f.write("$ %s\n\n--- stdout ---\n" % " ".join(lldb_cmd))
        f.write(proc.stdout)
        f.write("\n--- stderr ---\n")
        f.write(proc.stderr)

    expected = [
        out_prefix + ".udt_ptr.bin",
        out_prefix + ".udt_count.bin",
        out_prefix + ".roster.bin",
        out_prefix + ".scratch.bin",
        out_prefix + ".combo.bin",
        out_prefix + ".hexattacked.bin",
    ]
    missing = [p for p in expected if not os.path.exists(p) or os.path.getsize(p) == 0]
    if missing:
        print("ERROR: lldb did not produce all expected files. See %s" % log_path,
              file=sys.stderr)
        for p in missing:
            print("  missing/empty: %s" % p, file=sys.stderr)
        sys.exit(1)

    roster_base = None
    unit_count = None
    with open(out_prefix + ".udt_ptr.bin", "rb") as f:
        roster_base = struct.unpack("<I", f.read(4))[0]
    with open(out_prefix + ".udt_count.bin", "rb") as f:
        unit_count = struct.unpack("<i", f.read(4))[0]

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
