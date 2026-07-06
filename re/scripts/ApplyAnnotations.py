# Apply the git-tracked annotation DB (re/annotations/) onto the analyzed
# CWG2 program: function names + subsystem tags (Ghidra function tags),
# global labels, comments, and types from types.h. Fails loudly (ERROR
# lines, non-zero exit) if any address does not resolve — the
# Ghidra-version-drift detector. Re-run ExportDecomp.py afterwards so re/export/ shows the names.
# Usage: re/scripts/ghidra_run.sh re/scripts/ApplyAnnotations.py <annotations_dir>
# @category CWG2
import csv
import glob
import os
import sys

from ghidra.program.model.symbol import SourceType

args = getScriptArgs()
ann_dir = args[0]
errors = []


def rows(subdir):
    out = []
    for path in sorted(glob.glob(os.path.join(ann_dir, subdir, "*.tsv"))):
        with open(path, newline="") as f:
            # QUOTE_NONE matches LintAnnotations so apply and lint parse
            # identically (a literal '"' in a field is not a quote char).
            for row in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
                out.append((os.path.basename(path), row))
    return out


def unescape_comment(s):
    # README convention: "\n" -> newline, "\\n" -> literal backslash-n.
    # Two-pass via a placeholder so the literal-backslash case survives.
    return (s.replace("\\\\", "\0").replace("\\n", "\n").replace("\0", "\\"))


fm = currentProgram.getFunctionManager()
applied = {"names": 0, "tags": 0, "labels": 0, "comments": 0, "types": 0}

for frag, row in rows("functions.d"):
    fn = fm.getFunctionAt(toAddr(row["address"]))
    if fn is None:
        errors.append("%s: no function at %s (%s)"
                      % (frag, row["address"], row["name"] or "tag-only"))
        continue
    try:
        if row["name"]:
            fn.setName(row["name"], SourceType.USER_DEFINED)
            applied["names"] += 1
        if row["subsystem"]:
            fn.addTag(row["subsystem"])
            applied["tags"] += 1
    except Exception as e:
        errors.append("%s: apply failed at %s: %s" % (frag, row["address"], e))

for frag, row in rows("globals.d"):
    addr = toAddr(row["address"])
    if addr is None or not currentProgram.getMemory().contains(addr):
        errors.append("%s: bad address %s (%s)" % (frag, row["address"], row["name"]))
        continue
    try:
        createLabel(addr, row["name"], True, SourceType.USER_DEFINED)
        applied["labels"] += 1
    except Exception as e:
        errors.append("%s: apply failed at %s: %s" % (frag, row["address"], e))

comment_setters = {"plate": setPlateComment, "pre": setPreComment,
                   "eol": setEOLComment}
for frag, row in rows("comments.d"):
    setter = comment_setters.get(row["kind"])
    addr = toAddr(row["address"])
    if setter is None or addr is None:
        errors.append("%s: bad comment row %s/%s" % (frag, row["address"], row["kind"]))
        continue
    try:
        setter(addr, unescape_comment(row["comment"]))
        applied["comments"] += 1
    except Exception as e:
        errors.append("%s: apply failed at %s: %s" % (frag, row["address"], e))

types_path = os.path.join(ann_dir, "types.h")
if os.path.exists(types_path):
    from ghidra.app.util.cparser.C import CParser
    dtm = currentProgram.getDataTypeManager()
    before = dtm.getDataTypeCount(True)
    try:
        parser = CParser(dtm)
        with open(types_path) as f:
            parser.parse(f.read())
        applied["types"] = dtm.getDataTypeCount(True) - before
    except Exception as e:
        errors.append("types.h: parse failed: %s" % e)

if errors:
    for e in errors:
        print("ERROR: " + e)
    print("ApplyAnnotations: FAILED (%d errors)" % len(errors))
    # PyGhidra's script runner wraps script execution in a bare except that
    # logs and continues, so raising (or sys.exit) still exits 0. Hard-exit
    # so the failure is loud; this also skips PyGhidra's project save, so a
    # failed apply persists nothing.
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(1)
print("ApplyAnnotations: OK (%(names)d names, %(tags)d tags, "
      "%(labels)d labels, %(comments)d comments, %(types)d types)" % applied)
