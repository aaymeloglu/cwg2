# Force-promote the CWG2 dialog/window procedures that Ghidra's auto-analysis
# left as bare `LAB_` labels (reached only through the Win32 DialogBoxParamA /
# RegisterClass function-pointer tables, so no direct CALL made them functions).
# A LAB_ address cannot carry an annotation row -- ApplyAnnotations hard-fails on
# any address that is not a function -- so this pass createFunction()s each one,
# then writes the promoted inventory in re/functions.txt's exact format so a
# second strict-coverage gate can baseline against it.
#
# Idempotent by design: an address that is already a function is skipped, so
# re-running after a partial/failed cycle is safe. Run FIRST in the Task 5
# Ghidra cycle (before ApplyAnnotations / ApplyTypes / ExportDecomp):
#   re/scripts/ghidra_run.sh re/scripts/PromoteLabProcs.py re/functions-promoted.txt
#
# Mirrors ApplyAnnotations.py / ApplyTypes.py harness conventions: usage errors
# and uncaught exceptions route through _die (loud ERROR lines + os._exit(1),
# needed because PyGhidra's runner otherwise swallows exceptions and exits 0 with
# the project saved). A per-address promotion failure deliberately does NOT _die
# -- it is reported and the rest still persist (see the NOTE in _run). The size
# column is derived exactly as ExportFunctions.py does
# (fn.getBody().getNumAddresses()).
#
# @category CWG2
import os
import sys

# The union of the two LAB_ tables in re/notes/ui.md plus av.md's SmackerWinClass.
# Each entry: (address, source row). The tables in the notes are authoritative;
# this list was cross-checked against them (33 addresses total). If a note ever
# renames/re-scopes a proc, reconcile here.
LAB_PROCS = [
    # ui.md "Dialog-proc registration inventory" (template ID -> LAB_ proc).
    ("0045b3c0", "ui.md dlgproc 0x95 Victory Points"),
    ("0045b820", "ui.md dlgproc 0x96 Map Label"),
    ("004b4c70", "ui.md dlgproc 0x76 Edit Terrain Modifiers"),
    ("0047bbe0", "ui.md dlgproc 0x7c Name Change"),
    ("0044d8d0", "ui.md dlgproc 0xc3 MP Waiting-for-player"),
    ("0044d810", "ui.md dlgproc 0xc4 Name Game"),
    ("004cb410", "ui.md dlgproc 0x67 About Civil War Generals II"),
    ("004d01a0", "ui.md dlgproc 0x83 Game Speed Control"),
    ("0041cca0", "ui.md dlgproc 0xa1 Create/Edit Leader"),
    ("004d3150", "ui.md dlgproc 0xbe Options"),
    ("004b5900", "ui.md dlgproc 0xb8 Select a Session"),
    ("004a06c0", "ui.md dlgproc 0x9c Map Size"),
    ("0046b2d0", "ui.md dlgproc 0x8d Unit Organization"),
    ("00445cd0", "ui.md dlgproc 0x94 Terrain palette"),
    ("0046fa50", "ui.md dlgproc 0x9b Scenario Setup"),
    ("004d9a40", "ui.md dlgproc 0x9e Add/Edit Brigade"),
    ("0040c680", "ui.md dlgproc 0x82 Chat Mode"),
    ("004b5770", "ui.md dlgproc 0x7f untitled info panel"),
    ("0041a4c0", "ui.md dlgproc 0x7e title/splash"),
    # ui.md "LAB_ window-class wndprocs" (RegisterClass class -> LAB_ wndproc).
    ("004cfb20", "ui.md wndproc frame Civil War Generals II"),
    ("00478500", "ui.md wndproc Unit1WindowClass"),
    ("0044df70", "ui.md wndproc Unit2WindowClass"),
    ("0042c5a0", "ui.md wndproc MessageBarClass"),
    ("004bac90", "ui.md wndproc ButtonBar1Class"),
    ("0048a080", "ui.md wndproc ButtonBar2Class"),
    ("004c3c10", "ui.md wndproc TurnDisplayClass"),
    ("004cabf0", "ui.md wndproc CommandTentClass"),
    ("0042c660", "ui.md wndproc GenericWindowClass/WithCursor"),
    ("004d4580", "ui.md wndproc LoadSaveClass"),
    ("0047c2b0", "ui.md wndproc MyMsgBoxWindowClass"),
    ("004b1910", "ui.md wndproc MyMsgBoxWindowClassNew"),
    ("00431240", "ui.md wndproc GameIntroClass"),
    # av.md "LAB_00404510 (SmackerWinClass wndproc, Task 8 gap)".
    ("00404510", "av.md wndproc SmackerWinClass"),
]


def main():
    try:
        _run()
    except BaseException as ex:  # noqa: BLE001
        import traceback
        _die(["uncaught %s in main: %s" % (type(ex).__name__, ex),
              traceback.format_exc()])


def _run():
    args = getScriptArgs()  # noqa: F821 (injected by Ghidra)
    if not args:
        _die(["usage: PromoteLabProcs.py <promoted_inventory_out>"])
    out_path = args[0]

    fm = currentProgram.getFunctionManager()  # noqa: F821
    mem = currentProgram.getMemory()  # noqa: F821

    created, existing, failed = [], [], []
    for addr_s, source in LAB_PROCS:
        addr = toAddr(addr_s)  # noqa: F821
        if addr is None or not mem.contains(addr):
            failed.append((addr_s, source, "address not in program memory"))
            continue
        fn = fm.getFunctionAt(addr)
        if fn is not None:
            existing.append(addr_s)
            print("SKIP  %s already a function (%s) [%s]"
                  % (addr_s, fn.getName(), source))
            continue
        try:
            # Flat API: createFunction(entryPoint, name); None lets Ghidra
            # disassemble from the entry and auto-name it FUN_<addr>.
            fn = createFunction(addr, None)  # noqa: F821
        except Exception as ex:  # noqa: BLE001
            failed.append((addr_s, source, "createFunction raised: %s" % ex))
            continue
        if fn is None:
            failed.append((addr_s, source,
                           "createFunction returned None (undefined bytes / "
                           "data conflict at entry)"))
            continue
        created.append(addr_s)
        print("PROMOTE %s -> %s [%s]" % (addr_s, fn.getName(), source))

    print("PromoteLabProcs: %d created, %d already-function, %d failed "
          "(of %d)" % (len(created), len(existing), len(failed),
                       len(LAB_PROCS)))
    for addr_s, source, why in failed:
        print("FAILED %s [%s]: %s" % (addr_s, source, why))

    # Write the promoted inventory in re/functions.txt's exact format:
    #   "<addr> <name> <size>" where size is getBody().getNumAddresses(),
    # derived identically to ExportFunctions.py. Includes every address that IS
    # a function after this pass (freshly created + already-existing), sorted by
    # address so the ROW ORDER is stable across re-runs. Only ordering is stable:
    # the name column tracks whatever the project holds, so once Task 6 renames
    # these procs (FUN_* -> ui_*DlgProc) a re-run rewrites name/size -- judge
    # drift by the address column, like re/functions.txt (see re/README.md).
    # Failures are excluded -- they have no function to size -- and reported
    # loudly above/below.
    rows = []
    for addr_s, _source in LAB_PROCS:
        fn = fm.getFunctionAt(toAddr(addr_s))  # noqa: F821
        if fn is None:
            continue
        rows.append("%s %s %d" % (fn.getEntryPoint(), fn.getName(),
                                  fn.getBody().getNumAddresses()))
    rows.sort()
    with open(out_path, "w") as f:
        for line in rows:
            f.write(line + "\n")
    print("PromoteLabProcs: wrote %d rows to %s" % (len(rows), out_path))

    # NOTE: unlike ApplyAnnotations/ApplyTypes, a partial result here is NOT
    # corruption -- promotion is idempotent and the whole cycle (this script ->
    # ApplyAnnotations -> ApplyTypes -> Export) runs as separate invocations that
    # each reopen the SAVED project, so this pass MUST exit 0 to persist the
    # functions it created. So we do NOT _die on `failed`: a LAB_ that genuinely
    # won't promote (data conflict / undefined bytes) is reported loudly via the
    # FAILED lines + summary count above and the partial inventory is what Task 6
    # baselines against -- an honest partial beats losing every promotion to a
    # skipped save. Only a usage error / uncaught exception routes through _die.


def _die(errors):
    for e in errors:
        print("ERROR: " + e)
    print("PromoteLabProcs: FAILED (%d errors)" % len(errors))
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(1)  # loud like ApplyAnnotations; skips PyGhidra's project save


# PyGhidra resolves the injected API (getScriptArgs/currentProgram/toAddr/...) at
# call time via builtins, NOT by inserting them into this module's globals(), so
# `"getScriptArgs" in globals()` is False under the real harness and would never
# fire. `__name__ == "__main__"` is the working guard (True when run as a Ghidra
# script, False on import for a standalone test) -- matching test_*.py's idiom.
if __name__ == "__main__":
    main()
