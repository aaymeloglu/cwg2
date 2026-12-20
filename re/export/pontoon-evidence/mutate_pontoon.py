"""Mutation check for #333. PR A: the overlay retile (004995a0), its selectors, and the TILEINFO list
subfields (00475560). PR B: the river orders (00410550, 00410760, 00412950, 004bc390 cases 0 and 1,
0044cda0's tail) and their save record. Each mutant must fail a test under its filter. Run with
CWG2_DATA set to the CD so the [corpus] cases run rather than skip.
Usage: mutate_pontoon.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_pontoon.log."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

RT = "engine/src/rules/overlay_retile.cpp"
TI = "engine/src/gamedata/tileinfo.cpp"
RW = "engine/src/rules/river_works.cpp"
AS = "engine/src/rules/abatis_strip.cpp"
OR = "engine/src/rules/orders.cpp"
BS = "engine/src/rules/battle_state.cpp"
SF = "engine/src/shell/save_file.cpp"
BR = "engine/src/shell/battle_restore.cpp"
SC = "engine/src/shell/screens/battle_screen.cpp"
SI = "engine/src/shell/screens/battle_screen_input.cpp"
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
    "retile-slots-kept": [(RT, *cut("    cell.list3.assign(4, kNoOverlayId);  // 00499550\n"))],
    "retile-river-live-code": [(RT, "placeRiver(cell, tiles, trans, mhxCodeDigits(before.u13))",
                                "placeRiver(cell, tiles, trans, mhxCodeDigits(cell.u13))")],
    "retile-stream-no-city-lead": [(RT, *cut("            if (bits(cell) & kCity) d[0] = 5;\n"))],
    "retile-rail-no-city-lead": [(RT, *cut("            if (bits(cell) & kCity) d[0] = 3;\n"))],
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
    # ---- PR B ----
    # 00410550, 00410760
    "build-trans-unchecked": [(RW, *cut("    if (!trans.find(uint32_t(hex.u2) | terrain::kPontoon)) return false;  // 410564..410597\n"))],
    "build-bit-unset": [(RW, "    hex.u2 |= int(terrain::kPontoon);", "    (void)0;")],
    "build-no-retile": [(RW, "return overlay::placePontoon(hex, tiles) && retileOverlays(map, hex, tiles, trans);",
                         "return overlay::placePontoon(hex, tiles);")],
    "dismantle-bit-kept": [(RW, "    hex.u2 &= ~int(terrain::kPontoon);", "    (void)0;")],
    "dismantle-overlay-kept": [(RW, "    overlay::drop(hex, terrain::kPontoon, tiles);", "    (void)0;")],
    "dismantle-no-retile": [(RW, "    return retileOverlays(map, hex, tiles, trans);             // 4108cf", "    return true;  // 4108cf")],
    "work-commits-on-failure": [(RW, "    if (!done) return false;\n    *live = std::move(cell);\n",
                                 "    *live = cell;\n    if (!done) return false;\n")],
    "work-no-centre-rebuild": [(RW, *cut("    overlay::rebuildTerrainWord(*live, tiles);\n"))],
    # 00410550/00410760's rebuild loop stops after the centre (4106f5..41074e): rebuilding the six
    # neighbours as well must fail.
    "work-neighbours-rebuilt": [(RW, "    overlay::rebuildTerrainWord(*live, tiles);\n",
                                 "    overlay::rebuildTerrainWord(*live, tiles);\n"
                                 "    for (const auto& [c, r] : hexNeighbors(hexId / 100, hexId % 100))\n"
                                 "        if (MapHex* n = inMapBounds(map, c, r) ? hexAt(map, hexIdOf(c, r)) : nullptr) overlay::rebuildTerrainWord(*n, tiles);\n")],
    "work-no-unit-resort": [(RW, "    if (state && !state->unitsAt(hexId).empty())", "    if (false)")],
    "work-edit-unlogged": [(RW, *cut("    if (state) state->pontoonEdits.push_back(hexId);\n"))],
    # 00412950
    "word-trees-base-sets": [(RT, "hex.u2 = tile.terrFx == kTrees ? hex.u2 | int(kTrees) : int(tile.terrFx);",
                              "hex.u2 = int(tile.terrFx);")],
    "word-base-ors": [(RT, "hex.u2 = tile.terrFx == kTrees ? hex.u2 | int(kTrees) : int(tile.terrFx);",
                       "hex.u2 |= int(tile.terrFx);")],
    "word-first-base-only": [(RT, "        if (tile.id == hex.tileId) {  // 4129cc", "        if (!baseSeen && tile.id == hex.tileId) {  // 4129cc")],
    "word-no-break": [(RT, *cut("        if (baseSeen && (hex.list3.empty() || hex.list3[0] == kNoOverlayId)) break;  // 412a04..412a15\n"))],
    "word-base-rows-as-overlays": [(RT, *cut("        if (tile.overlayClass == 0) continue;  // 412a17..412a5f\n"))],
    # P333-R1 fold: FortPatch and buildAbatis rebuild the words with 00412950
    "fort-centre-no-rebuild": [(AS, *cut("        overlay::rebuildTerrainWord(centre, tiles);\n"))],
    # Not a mutant: the neighbours' rebuild. A retiled neighbour keeps its fort or ruin bit and every CD fort
    # row carries only that bit, so "fort-neighbours-no-rebuild" survived; it replaces placeOverlay's OR.
    "abatis-build-no-rebuild": [(AS, "    overlay::rebuildTerrainWord(hex, tiles);  // 00412950, the centre only", "    (void)0;  //")],
    # 004bc390 case order, probe and replay
    "case-fort-first": [(AS, "    if (u2 & terrain::kRiver) return (u2 & terrain::kPontoon) ? EngineerWork::kDismantlePontoon : EngineerWork::kBuildPontoon;\n    if (u2 & terrain::kFort) return EngineerWork::kRuinFort;\n",
                         "    if (u2 & terrain::kFort) return EngineerWork::kRuinFort;\n    if (u2 & terrain::kRiver) return (u2 & terrain::kPontoon) ? EngineerWork::kDismantlePontoon : EngineerWork::kBuildPontoon;\n")],
    "probe-build-unchecked": [(AS, "    case EngineerWork::kBuildPontoon: return buildPontoon(map, candidate, tiles, trans);",
                               "    case EngineerWork::kBuildPontoon: return true;")],
    "probe-dismantle-unchecked": [(AS, "    case EngineerWork::kDismantlePontoon: return dismantlePontoon(map, candidate, tiles, trans);",
                                   "    case EngineerWork::kDismantlePontoon: return false;")],
    "replay-pontoons-skipped": [(AS, "    for (const int hexId : state.pontoonEdits)\n        if (!workRiver(nullptr, map, tileInfo, trans, hexId)) return false;\n", "")],
    "replay-failure-ignored": [(AS, "        if (!workRiver(nullptr, map, tileInfo, trans, hexId)) return false;\n",
                                "        (void)workRiver(nullptr, map, tileInfo, trans, hexId);\n")],
    # 004bc390 4bc5d9..4bc5f5, 0046c670
    "bridge-engineer-kept": [(OR, *cut("            state.deleteFromRoster(unitIdx);\n"))],
    "dismantle-deletes": [(OR, "const bool bridge = hex && engineerWorkCase(*hex) == EngineerWork::kBuildPontoon;",
                           "const bool bridge = hex != nullptr;")],
    "bridge-never-eliminates": [(OR, "result.sideEliminated = !sideHasLivingUnits(state, unit.side);", "result.sideEliminated = false;")],
    "delete-men-kept": [(BS, "    unit.menAtRemoval = unit.men;\n    unit.men = 0;\n", "    unit.menAtRemoval = unit.men;\n")],
    "delete-men-unrecorded": [(BS, "    unit.menAtRemoval = unit.men;\n    unit.men = 0;\n", "    unit.men = 0;\n")],
    "delete-not-exited": [(BS, "    unit.outcomeCode = kOutcomeExited;\n    unit.menAtRemoval", "    unit.menAtRemoval")],
    # Not a mutant: deleteFromRoster's sortStacksByRoster (46c7d0) moved here unchanged from applyBoardExit.
    # Taking one unit out of a sorted cell leaves it sorted, so "delete-cell-unsorted" survived [stage333].
    # the save record
    "save-version-ungated": [(SF, *cut('    require(save.version >= 10 || state.pontoonEdits.empty(), "pontoons require save version 10");\n'))],
    "save-ids-unchecked": [(SF, "[](int id) { return id >= 0 && id < 10000; }),\n            \"invalid pontoon hexes\"",
                            "[](int) { return true; }),\n            \"invalid pontoon hexes\"")],
    "save-edits-unwritten": [(SF, *cut('        writeHexes("pontoonedits", save.state.pontoonEdits);\n'))],
    "save-edits-unread": [(SF, *cut('            save.state.pontoonEdits = csvSplitInts(terrain.optValue("pontoonedits", ""));\n'))],
    "restore-no-transfx": [(BR, " ||\n        !save.state.pontoonEdits.empty())", ")")],
    # 0044a3e0 twice (4bc5e6, 4bc5fd) and 0044cda0's tail
    "bridge-no-first-pick": [(SC, "            next = unitCycle_.pick(*unitIdx, UnitCycle::Step::kNext);\n", "")],
    "bridge-single-pick": [(SC, "const std::optional<int> pick = unitCycle_.pick(next, UnitCycle::Step::kNext);",
                            "const std::optional<int> pick = next;")],
    "bridge-elimination-ignored": [(SC, "    if (sideEliminated) {\n        model_.selectedUnit.reset();", "    if (false) {\n        model_.selectedUnit.reset();")],
    "bridge-tail-skipped": [(SC, "    if (successor && !closeUnitOrder(model_.state, *successor, input_.ruleTables())) return;\n",
                             "    if (successor) return;\n")],
    "bridge-tail-not-done": [(SC, *cut("    if (successor) unitCycle_.setDone(*successor, true);\n"))],
    "bridge-tail-no-skip": [(SC, "    if (successor) unitCycle_.setDone(*successor, true);\n    input_.recomputeMoveRange();\n    if (input_.autoSelectNextUnit()) skipUnit(ctx);\n",
                             "    if (successor) unitCycle_.setDone(*successor, true);\n    input_.recomputeMoveRange();\n")],
    "bridge-tail-on-engineer": [(SC, "model_.state.nextRosterRecordAfter(model_.state.units[size_t(engineer)].rosterIndex)",
                                 "model_.state.units[size_t(engineer)].rosterIndex")],
    "bridge-order-tail-run": [(SI, "    if (result.engineerConsumed) {\n        if (visible) playUnitVoice(unitIdx, SoundFxAction::kDigin);\n        return result;\n    }\n", "")],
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
