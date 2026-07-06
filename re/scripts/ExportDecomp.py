# Ghidra post-analysis script: batch-export decompilation artifacts for
# offline analysis into <out_dir> (gitignored re/export/):
#   decomp/<addr>_<name>.c  decompiled C, one file per non-thunk function
#   callgraph.txt           "<caller_addr> <callee_addr>", one edge per line
#   strings.txt             "<addr>\t<escaped string>\t<space-sep ref fn addrs>"
#   imports.txt             "<library>\t<symbol>\t<space-sep ref fn addrs>"
#   failures.txt            "<addr> <name> <reason>" for undecompilable fns
# Usage: re/scripts/ghidra_run.sh re/scripts/ExportDecomp.py <out_dir>
# @category CWG2
import os
import re
import shutil

from ghidra.app.decompiler import DecompInterface
from ghidra.util.task import ConsoleTaskMonitor

args = getScriptArgs()
out_dir = args[0]
decomp_dir = os.path.join(out_dir, "decomp")
if os.path.isdir(decomp_dir):
    shutil.rmtree(decomp_dir)
os.makedirs(decomp_dir)

monitor = ConsoleTaskMonitor()
fm = currentProgram.getFunctionManager()
refman = currentProgram.getReferenceManager()
listing = currentProgram.getListing()


def fn_addr(fn):
    return fn.getEntryPoint().toString()


def tsv_escape(s):
    return (str(s).replace("\\", "\\\\").replace("\t", "\\t")
            .replace("\n", "\\n").replace("\r", "\\r"))


def ref_fn_addrs(addr):
    found = set()
    for ref in refman.getReferencesTo(addr):
        f = fm.getFunctionContaining(ref.getFromAddress())
        if f is not None:
            found.add(fn_addr(f))
    return sorted(found)


ifc = DecompInterface()
ifc.openProgram(currentProgram)

count, failures = 0, []
try:
    for fn in fm.getFunctions(True):
        if fn.isThunk():
            continue
        try:
            res = ifc.decompileFunction(fn, 60, monitor)
            if res.decompileCompleted():
                # Sanitize the name for use in a filename (renamed functions may
                # contain /, :, etc.); the <addr> prefix keeps names unique and
                # downstream tooling joins on address.
                safe = re.sub(r'[^A-Za-z0-9_.@-]', '_', fn.getName())
                path = os.path.join(decomp_dir, "%s_%s.c" % (fn_addr(fn), safe))
                with open(path, "w") as f:
                    f.write(res.getDecompiledFunction().getC())
                count += 1
            else:
                msg = (res.getErrorMessage() or "unknown").replace("\n", " ").strip()
                failures.append("%s %s %s" % (fn_addr(fn), fn.getName(), msg))
        except Exception as e:
            msg = str(e).replace("\n", " ").strip()
            failures.append("%s %s %s" % (fn_addr(fn), fn.getName(), msg))
finally:
    ifc.dispose()

with open(os.path.join(out_dir, "failures.txt"), "w") as f:
    for line in failures:
        f.write(line + "\n")

with open(os.path.join(out_dir, "callgraph.txt"), "w") as f:
    for fn in fm.getFunctions(True):
        for callee in sorted(fn.getCalledFunctions(monitor), key=fn_addr):
            f.write("%s %s\n" % (fn_addr(fn), fn_addr(callee)))

with open(os.path.join(out_dir, "strings.txt"), "w") as f:
    for d in listing.getDefinedData(True):
        if d.hasStringValue():
            f.write("%s\t%s\t%s\n"
                    % (d.getAddress(), tsv_escape(d.getValue()),
                       " ".join(ref_fn_addrs(d.getAddress()))))

with open(os.path.join(out_dir, "imports.txt"), "w") as f:
    for sym in currentProgram.getSymbolTable().getExternalSymbols():
        callers = set()
        for ref in sym.getReferences():
            fn = fm.getFunctionContaining(ref.getFromAddress())
            if fn is not None and not fn.isThunk():
                callers.add(fn_addr(fn))
            thunk = fm.getFunctionAt(ref.getFromAddress())
            if thunk is not None:
                for caller in thunk.getCallingFunctions(monitor):
                    callers.add(fn_addr(caller))
        f.write("%s\t%s\t%s\n" % (tsv_escape(sym.getParentNamespace().getName()),
                                  tsv_escape(sym.getName()),
                                  " ".join(sorted(callers))))

print("ExportDecomp: %d functions decompiled, %d failures -> %s"
      % (count, len(failures), out_dir))
