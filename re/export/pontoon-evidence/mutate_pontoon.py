"""Mutation check for #333 PR A: the overlay retile (004995a0), its selectors, and the TILEINFO list
subfields (00475560). Each mutant must fail a test under its filter.
Usage: mutate_pontoon.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_pontoon.log."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

RT = "engine/src/rules/overlay_retile.cpp"
TI = "engine/src/gamedata/tileinfo.cpp"
F = "[stage333]"


def cut(old):
    return (old, "")


MUTANTS = {
    # 004990e0. Not a mutant: its sides-only first pass. Each centre try compares the same sides, so
    # dropping that pass changed no answer ("stream-sides-skipped" survived); the port folds it away.
    "stream-centre4-with-river": [(RT, "    if ((stream || !river) && withCentre(4)) return true;\n",
                                   "    if (withCentre(4)) return true;\n")],
    "stream-centre0-always": [(RT, *cut("    if (stream || river) return false;\n"))],
    # 00499b40 leaves u2 alone
    "place-sets-u2": [(RT, "        sortSlots(hex, tiles);\n        return true;\n",
                       "        sortSlots(hex, tiles);\n        hex.u2 |= int(tile.terrFx);\n        return true;\n")],
    # 004995a0 dispatch
    "retile-slots-kept": [(RT, *cut("    hex->list3.assign(4, kNoOverlayId);  // 00499550\n"))],
    "retile-river-live-code": [(RT, "placeRiver(*hex, tiles, trans, mhxCodeDigits(before.u13))",
                                "placeRiver(*hex, tiles, trans, mhxCodeDigits(hex->u13))")],
    "retile-stream-no-city-lead": [(RT, *cut("            if (bits(*hex) & kCity) d[0] = 5;\n"))],
    "retile-rail-no-city-lead": [(RT, *cut("            if (bits(*hex) & kCity) d[0] = 3;\n"))],
    # 004a4250
    "stream-trans-unchecked": [(RT, *cut("    if (!admitted(trans, bits(hex) | kStream)) return false;\n"))],
    "stream-coast-unread": [(RT, "            !anyMatches(tile.streamPatterns, code) || !matches(tile.coastPattern, hex.u12))\n",
                             "            !anyMatches(tile.streamPatterns, code))\n")],
    "stream-alone-keeps-bit": [(RT, *cut("        clearBits(hex, kStream);\n"))],
    # 004a4c10
    "river-alone-as-overlay": [(RT, "        asOverlay = false;\n        clearBits(hex, kRiver);\n",
                                "        clearBits(hex, kRiver);\n")],
    # 004a25a0
    "road-any-row-on-road-hex": [(RT, *cut("        if (asOverlay && (bits(hex) & kRoads) && !(tile.terrFx & kRoads)) continue;\n"))],
    "road-fort-unread": [(RT, "    const bool fortified = bits(hex) & (kFort | kRuin);\n    const int code = encode(d);\n",
                          "    const bool fortified = false;\n    const int code = encode(d);\n")],
    "road-trees-not-redone": [(RT, "        return !trees || retileTrees(hex, tiles, trans);\n", "        return true;\n")],
    # 004a2920
    "cityroad-no-lead5": [(RT, *cut("    if (d[0] != 0) d[0] = 5;\n"))],
    "cityroad-no-neighbour": [(RT, "d[side + 1] = 3;", ";")],
    "cityroad-major-road-admitted": [(RT, *cut("    if (bits(hex) & (kMajorRoad | kSunkenRoad)) return false;\n"))],
    # 0040eb80
    "coast-no-decrement": [(RT, "!(tile.terrFx & kCoast)) continue;\n        if (!matches(tile.pattern, hex.u4) && !matches(tile.pattern, hex.u4, true)) continue;\n",
                            "!(tile.terrFx & kCoast)) continue;\n        if (!matches(tile.pattern, hex.u4)) continue;\n")],
    "coast-code-wildcard": [(RT, "!matches(tile.coastPattern, code, false, true))", "!matches(tile.coastPattern, code))")],
    # 004a5600, 004a6010, 004a3570
    "rail-alone-keeps-overlay": [(RT, "        clearBits(hex, kRail);\n        drop(hex, kRail, tiles);\n",
                                  "        clearBits(hex, kRail);\n")],
    "unbuilt-alone-as-overlay": [(RT, "        asOverlay = false;\n        clearBits(hex, kUnbuiltRail);\n",
                                  "        clearBits(hex, kUnbuiltRail);\n")],
    "wall-code-tile-only": [(RT, "!matches(tile.wallPattern, code))  // 004994d0",
                             "!matches(tile.wallPattern, code, false, true))  // 004994d0")],
    # 00410980
    "pontoon-stream-unread": [(RT, " && baseMatches(tile, hex) && streamMatches(tile.streamPatterns, hex.u13, bits(hex)))",
                               " && baseMatches(tile, hex))")],
    # 00411380, 004118b0
    "trees-base-as-overlay": [(RT, *cut("        if (!asOverlay) {\n            hex.tileId = tile.id;\n            return true;\n        }\n"))],
    "trees-class-gate-dropped": [(RT, "        if ((asOverlay && tile.overlayClass == 0) || !(tile.terrFx & kTrees) ||",
                                  "        if (!(tile.terrFx & kTrees) ||")],
    "trees-base-list-only": [(RT, "            !admitted(trans, bits(hex) | tile.terrFx) || !(baseListed(tile, hex) || hex.u4 != 0) ||\n",
                              "            !admitted(trans, bits(hex) | tile.terrFx) || !baseListed(tile, hex) ||\n")],
    "trees-swamp-kept": [(RT, *cut("    clearBits(hex, kSwamp);\n"))],
    # 0040d150, 0040dad0
    "fort-class-always": [(RT, "(d[0] != 0 && !(tile.terrFx & bit))", "!(tile.terrFx & bit)")],
    "fort-code-wildcard": [(RT, "!matches(tile.fortPattern, code, false, true)", "!matches(tile.fortPattern, code)")],
    "fort-zero-kept": [(RT, "    if (code == 0)\n        drop(hex, bit, tiles);\n", "    if (code == 0)\n        ;\n")],
    "fort-trans-unchecked": [(RT, "    else if (!admitted(trans, bits(hex) | bit))\n", "    else if (false)\n")],
    # 00475560 through readPatterns
    "subfield-defaults-kept": [(TI, "                value = parseIntLenient(kept);\n",
                                "                if (!kept.empty()) value = parseIntLenient(kept);\n")],
    "subfield-quotes-kept": [(TI, "if ((text[start] >= '0' && text[start] <= '9') || text[start] == '-') kept += text[start];",
                              "kept += text[start];")],
    "absent-cell-zeroed": [(TI, *cut("            if (text.empty()) return;\n"))],
    "stream-column-unread": [(TI, *cut("        readPatterns(stream, row.streamPatterns);\n"))],
    "coast-column-unread": [(TI, *cut("        row.coastPattern = cellIntAt(t, int(r), coast, 0);\n"))],
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_pontoon.log"), "a")


def say(line):
    print(line, flush=True)
    log.write(line + "\n")
    log.flush()


def tests():
    return [str(root / "build/cwg2_tests"), F]


results = {}
try:
    head = subprocess.run(["git", "-C", str(root), "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}: {' '.join(only) or 'every mutant'}")
    subprocess.run(build, check=True, capture_output=True)
    ls = subprocess.run(tests() + ["--list-tests"], capture_output=True, text=True).stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    clean = subprocess.run(tests(), capture_output=True, text=True)
    assert n > 0 and clean.returncode == 0 and "skipped" not in clean.stdout, "the clean tree must pass"
    say(f"baseline {F}: {n} test cases pass")
    for name in names:
        texts = dict(originals)
        for f, old, new in MUTANTS[name]:
            assert texts[f].count(old) == 1, (name, f, old)
            texts[f] = texts[f].replace(old, new)
        for f, _, _ in MUTANTS[name]:
            (root / f).write_text(texts[f])
        b = subprocess.run(build, capture_output=True)
        for f, _, _ in MUTANTS[name]:
            (root / f).write_text(originals[f])
        if b.returncode != 0:
            results[name] = "BUILD FAIL"
        else:
            t = subprocess.run(tests(), capture_output=True, text=True, errors="replace")
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items():
        (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
