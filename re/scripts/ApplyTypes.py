# Apply the recovered CWG2 record layouts (re/types.h) onto the analyzed
# program: build one Ghidra Structure per struct in a "cwg2" data-type
# category, then type each known global that holds one of those records.
#
# Mirrors ApplyAnnotations.py's harness conventions (getScriptArgs, loud
# ERROR lines + os._exit(1) on any drift so a failed apply persists nothing,
# category rebuilt from scratch so re-runs are idempotent). Run in the Task 5
# Ghidra cycle AFTER ApplyAnnotations.py (it needs the global labels):
#   re/scripts/ghidra_run.sh re/scripts/ApplyTypes.py re/types.h
#
# The header-parsing half (parse_header / verify_structs) is pure Python with
# no Ghidra imports, so it can be exercised standalone (from re/scripts/):
#   python3 -c "import ApplyTypes; ApplyTypes.selftest('../types.h')"
#
# Per-global apply choice (struct -> global, pointer vs in-place array). The
# form follows each global's documented type in re/annotations/globals.d/:
#
#   global            addr        struct             form          why
#   ---------------------------------------------------------------------------
#   g_UnitBattleData  0x005e067c  Cwg2UnitBattleRec  Rec*          globals.d void*: pointer to heap on-board array
#   g_UnitDataTable   0x007d0fc0  Cwg2UnitRosterRec  Rec*          globals.d void*: pointer to heap roster table
#   g_UnitDbTable     0x005f3e1c  Cwg2UnitDbRec      Rec*          globals.d void*: pointer to heap unit DB
#   g_TileInfoTable   0x007d05c4  Cwg2TileInfoRow    Rec*          globals.d void*: pointer to heap tile-info table
#   g_AiOrderQueue    0x005b0880  Cwg2AiOrderRec     Rec[0x1450]   in-place array (&g_AiOrderQueue+idx*0x24), sized MAX_AI_ORDERS
#   g_MapHexGrid      0x00636340  Cwg2MapHexRec      Rec[10000]    globals.d int[10000][42]: in-place 100x100 hex array
#
# @category CWG2
import os
import re
import sys

# ---------------------------------------------------------------------------
# Pure-Python header reader (no Ghidra) --------------------------------------
# ---------------------------------------------------------------------------

# C scalar -> byte width. Only the widths re/types.h actually uses.
_CTYPE_SIZE = {
    "uint8_t": 1, "int8_t": 1, "char": 1,
    "uint16_t": 2, "int16_t": 2,
    "uint32_t": 4, "int32_t": 4,
}

# A field line: "<ctype> <name>[<len>]; ... /* @0xOFF ... */"
_FIELD_RE = re.compile(
    r"^\s*(?P<ctype>\w+)\s+(?P<name>\w+)(?:\[(?P<arr>\w+)\])?\s*;"
    r".*?/\*\s*@0x(?P<off>[0-9a-fA-F]+)\b")
_STRUCT_OPEN_RE = re.compile(r"typedef\s+struct\s*\{")
# A closing "} Name;" line. The bare form finds every struct terminator; the
# full form additionally requires the "/* sizeof == 0xNN */" contract comment.
_STRUCT_CLOSE_BARE_RE = re.compile(r"^\}\s*(?P<name>\w+)\s*;")
_STRUCT_CLOSE_RE = re.compile(
    r"^\}\s*(?P<name>\w+)\s*;\s*/\*\s*sizeof\s*==\s*0x(?P<size>[0-9a-fA-F]+)")


def parse_header(path):
    """Parse re/types.h into a list of struct dicts:
        {name, size, fields: [{off, ctype, arr, name, nbytes}]}
    Only lines carrying a /* @0xOFF */ comment count as fields; the
    _Static_assert / typedef-char guard lines and comments are ignored.
    """
    structs = []
    cur = None
    with open(path) as f:
        for line in f:
            if cur is None:
                if _STRUCT_OPEN_RE.search(line):
                    cur = []
                continue
            bare = _STRUCT_CLOSE_BARE_RE.match(line)
            if bare:
                close = _STRUCT_CLOSE_RE.match(line)
                if close is None:
                    # A "} Name;" without the sizeof comment would otherwise be
                    # skipped, silently merging this struct into the next.
                    raise ValueError(
                        "struct %s close line missing '/* sizeof == 0xNN */' "
                        "comment: %s" % (bare.group("name"), line.strip()))
                structs.append({
                    "name": close.group("name"),
                    "size": int(close.group("size"), 16),
                    "fields": cur,
                })
                cur = None
                continue
            m = _FIELD_RE.match(line)
            if not m:
                continue  # brace lines, comments, blank lines
            ctype = m.group("ctype")
            if ctype not in _CTYPE_SIZE:
                raise ValueError("unknown C type %r in %s" % (ctype, line.strip()))
            arr = m.group("arr")
            count = int(arr, 0) if arr is not None else 1
            cur.append({
                "off": int(m.group("off"), 16),
                "ctype": ctype,
                "arr": (count if arr is not None else None),
                "name": m.group("name"),
                "nbytes": _CTYPE_SIZE[ctype] * count,
            })
    if cur is not None:
        raise ValueError("unterminated struct in %s" % path)
    return structs


def verify_structs(structs):
    """Every struct must tile exactly: each field starts where the previous one
    ended (no gap, no overlap), and the fields fill the declared sizeof with
    nothing left over. This is what makes the Ghidra insert-at-cursor build safe
    and catches a field line whose @0xOFF comment was dropped (it would leave a
    gap here rather than failing only in the live run). Returns list of errors."""
    errors = []
    for s in structs:
        prev_end = 0
        for fld in s["fields"]:
            off = fld["off"]
            if off != prev_end:
                errors.append(
                    "%s.%s: offset 0x%x does not abut prior field end 0x%x "
                    "(gap or overlap)" % (s["name"], fld["name"], off, prev_end))
            prev_end = off + fld["nbytes"]
        if prev_end != s["size"]:
            errors.append("%s: fields tile to 0x%x but sizeof is 0x%x"
                          % (s["name"], prev_end, s["size"]))
    return errors


def selftest(path):
    """Standalone sanity print used from python3 -c."""
    structs = parse_header(path)
    errors = verify_structs(structs)
    for s in structs:
        print("%-20s sizeof=0x%-4x fields=%d"
              % (s["name"], s["size"], len(s["fields"])))
    if errors:
        for e in errors:
            print("ERROR: " + e)
        raise SystemExit("verify_structs found %d problem(s)" % len(errors))
    print("OK: %d structs, all fields tile exactly to declared sizeof"
          % len(structs))
    return structs


# ---------------------------------------------------------------------------
# Ghidra apply half ----------------------------------------------------------
# ---------------------------------------------------------------------------

CATEGORY = "cwg2"

# struct name -> (global label, address, apply form). "ptr" types the global as
# pointer-to-struct; ("array", N) types it as an in-place Rec[N].
APPLY = {
    "Cwg2UnitBattleRec": ("g_UnitBattleData", "005e067c", "ptr"),
    "Cwg2UnitRosterRec": ("g_UnitDataTable", "007d0fc0", "ptr"),
    "Cwg2UnitDbRec":     ("g_UnitDbTable", "005f3e1c", "ptr"),
    "Cwg2TileInfoRow":   ("g_TileInfoTable", "007d05c4", "ptr"),
    "Cwg2AiOrderRec":    ("g_AiOrderQueue", "005b0880", ("array", 0x1450)),
    "Cwg2MapHexRec":     ("g_MapHexGrid", "00636340", ("array", 10000)),
}


def _ghidra_dt(field, mod):
    """Map a parsed field to a Ghidra DataType (ptr32 fields -> uint32)."""
    base = {
        "uint8_t": mod.ByteDataType(), "int8_t": mod.SignedByteDataType(),
        "char": mod.CharDataType(),
        "uint16_t": mod.UnsignedShortDataType(), "int16_t": mod.ShortDataType(),
        "uint32_t": mod.UnsignedIntegerDataType(), "int32_t": mod.IntegerDataType(),
    }[field["ctype"]]
    if field["arr"] is not None:
        return mod.ArrayDataType(base, field["arr"], base.getLength())
    return base


def main():
    # PyGhidra's script runner swallows uncaught exceptions, logs them, and
    # exits 0 with the project still saved (ApplyAnnotations.py documents this).
    # So route EVERYTHING -- a parse_header ValueError, a Ghidra API exception in
    # the category rebuild -- through _die's loud os._exit(1); otherwise Task 5
    # would report success with zero types applied.
    try:
        _run()
    except BaseException as ex:  # noqa: BLE001
        import traceback
        _die(["uncaught %s in main: %s" % (type(ex).__name__, ex),
              traceback.format_exc()])


def _run():
    import ghidra.program.model.data as dtypes
    from ghidra.program.model.data import (
        StructureDataType, ArrayDataType, PointerDataType, CategoryPath,
        DataTypeConflictHandler)
    from ghidra.program.model.data import DataUtilities

    args = getScriptArgs()  # noqa: F821 (injected by Ghidra)
    header_path = args[0] if args else "re/types.h"
    errors = []

    structs = parse_header(header_path)
    for e in verify_structs(structs):
        errors.append("types.h: " + e)
    if errors:
        _die(errors)

    dtm = currentProgram.getDataTypeManager()  # noqa: F821
    monitor_ = monitor  # noqa: F821

    # Idempotent: drop the whole cwg2 category (types + subtree) and rebuild.
    root = dtm.getRootCategory()
    old = dtm.getCategory(CategoryPath("/" + CATEGORY))
    if old is not None:
        for dt in old.getDataTypes():
            dtm.remove(dt, monitor_)
        root.removeCategory(CATEGORY, monitor_)
    dtm.createCategory(CategoryPath("/" + CATEGORY))
    cat_path = CategoryPath("/" + CATEGORY)

    # Build every struct (explicit insertAtOffset over a growing structure; the
    # gap fields in types.h tile the record so each field appends contiguously).
    # We track the expected offset with our own cursor rather than st.getLength()
    # -- an empty/not-yet-defined StructureDataType reports length 1, not 0, so
    # probing it would misfire on the very first field of every struct.
    built = {}
    for s in structs:
        st = StructureDataType(cat_path, s["name"], 0)
        cursor = 0
        for fld in s["fields"]:
            dt = _ghidra_dt(fld, dtypes)
            if cursor != fld["off"]:
                errors.append("%s: field %s expected at 0x%x but cursor is 0x%x"
                              % (s["name"], fld["name"], fld["off"], cursor))
                break
            st.insertAtOffset(fld["off"], dt, dt.getLength(), fld["name"], None)
            cursor += dt.getLength()
        if st.getLength() != s["size"]:
            errors.append("%s: built length 0x%x != declared sizeof 0x%x"
                          % (s["name"], st.getLength(), s["size"]))
        built[s["name"]] = dtm.addDataType(st, DataTypeConflictHandler.REPLACE_HANDLER)
    if errors:
        _die(errors)

    # Type each documented global with its record.
    listing = currentProgram.getListing()  # noqa: F821
    applied = 0
    for name, (label, addr_s, form) in sorted(APPLY.items()):
        st = built.get(name)
        if st is None:
            errors.append("%s: struct not found in types.h" % name)
            continue
        addr = toAddr(addr_s)  # noqa: F821
        if addr is None or not currentProgram.getMemory().contains(addr):  # noqa: F821
            errors.append("%s: bad address %s (%s)" % (name, addr_s, label))
            continue
        if form == "ptr":
            apply_dt = PointerDataType(st)
        else:
            _, count = form
            apply_dt = ArrayDataType(st, count, st.getLength())
        try:
            listing.clearCodeUnits(addr, addr.add(apply_dt.getLength() - 1), False)
            DataUtilities.createData(
                currentProgram, addr, apply_dt, apply_dt.getLength(), False,  # noqa: F821
                DataUtilities.ClearDataMode.CLEAR_ALL_CONFLICT_DATA)
            applied += 1
        except Exception as ex:  # noqa: BLE001
            errors.append("%s: apply at %s failed: %s" % (name, addr_s, ex))
    if errors:
        _die(errors)

    print("ApplyTypes: OK (%d structs built, %d globals typed)"
          % (len(built), applied))


def _die(errors):
    for e in errors:
        print("ERROR: " + e)
    print("ApplyTypes: FAILED (%d errors)" % len(errors))
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(1)  # loud like ApplyAnnotations; skips PyGhidra's project save


# PyGhidra resolves the injected API (getScriptArgs/currentProgram/toAddr/...) at
# call time via builtins, NOT by inserting them into this module's globals(), so
# `"getScriptArgs" in globals()` is False under the real harness and would never
# fire -- ApplyTypes would silently apply zero types. `__name__ == "__main__"` is
# the working guard: True when run as a Ghidra script, False on `import ApplyTypes`
# for selftest()/unittest.
if __name__ == "__main__":
    main()
