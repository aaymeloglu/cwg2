# Ghidra post-analysis script: dump "entry_address name size_in_bytes"
# for every discovered function, one per line.
# Usage: analyzeHeadless ... -postScript ExportFunctions.py <output_path>
# @category CWG2
import java.io.PrintWriter as PrintWriter

args = getScriptArgs()
out_path = args[0] if len(args) > 0 else "functions.txt"
out = PrintWriter(out_path)
count = 0
for fn in currentProgram.getFunctionManager().getFunctions(True):
    out.println("%s %s %d" % (fn.getEntryPoint(), fn.getName(),
                              fn.getBody().getNumAddresses()))
    count += 1
out.close()
print("Exported %d functions to %s" % (count, out_path))
