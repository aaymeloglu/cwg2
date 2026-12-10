"""Mutation check for Stage 49 lane A (stage49-movement): moveCost's road loop (#233) and hexside test (#232),
and the move flood's insertion-order open list (#231). Each mutant must fail a test under its filter.
Usage: mutate_s49_movement.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s49_movement.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COST = "engine/src/rules/movement_cost.cpp"
FLOW = "engine/src/rules/movement_flow.cpp"

F = "[stage49],[approach],[flee]"

ABATIS = "        else if (row->contig == 888)\n            folded += 2;\n"
RESTORE = "    return folded < 1 ? seed : folded;\n"
LOOP = "    int cost = roadFoldedCost(unit, unitTypes, map, terrFx, transFx, fromHexId, toHexId, seed);\n"
SIDE = "    if (!hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId)) return kBlockedMoveCost;\n"
KEY = "        const std::pair<int, int> key{cost, sequence_++};\n"
REQUEUE = ("        if (const auto it = queued_.find(hexId); it != queued_.end()) open_.erase(it->second);\n"
           "        const std::pair<int, int> key{cost, sequence_++};\n")
KEEP_SEQ = ("        int seq = sequence_++;\n"
            "        if (const auto it = queued_.find(hexId); it != queued_.end()) {\n"
            "            seq = it->second.second;\n"
            "            open_.erase(it->second);\n"
            "        }\n"
            "        const std::pair<int, int> key{cost, seq};\n")

OLD_ARM = ("    int cost = seed;\n"
           "    if (const int roadId = roadFollowId(map, transFx, fromHexId, toHexId); roadId > 0)\n"
           "        if (const TerrFxRow* row = terrFx.find(roadId, unitClassOf(unit, unitTypes), unit.formation))\n"
           "            cost = row->contig == 888 ? seed + 2 : row->contig != 0 ? row->contig : seed;\n")

MUTANTS = {
    # #233: the road loop (00414b30)
    "fold-abatis-road-row-only": (F, [(COST, ABATIS, ABATIS.replace("row->contig == 888", "id == roadId && row->contig == 888"))]),
    "fold-abatis-ignored": (F, [(COST, ABATIS, ABATIS.replace("folded += 2", "folded += 0"))]),
    "fold-seed-not-restored": (F, [(COST, RESTORE, "    return folded;\n")]),
    "movecost-no-road-loop": (F, [(COST, LOOP, "    int cost = seed;\n")]),
    # moveCost's own gate, under the new cases only: the pre-#233 single-row arm (888 gives seed + 2)
    "movecost-old-single-row-arm": ("[stage49]", [(COST, LOOP, OLD_ARM)]),
    # #232: 00415520 on ordinary moves
    "movecost-no-hexside": (F, [(COST, SIDE, "")]),
    # #231: 0045e340's insertion order
    "flood-ties-by-hex-id": (F, [(FLOW, KEY, "        const std::pair<int, int> key{cost, hexId};\n")]),
    "flood-ties-lifo": (F, [(FLOW, KEY, "        const std::pair<int, int> key{cost, -sequence_++};\n")]),
    "flood-requeue-keeps-place": (F, [(FLOW, REQUEUE, KEEP_SEQ)]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s49_movement.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
    """The clean tree must pass with a non-empty match and no skip, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(filt) + ["--list-tests"], capture_output=True, text=True, errors="replace").stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(filt), capture_output=True, text=True, errors="replace")
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r}"
    say(f"baseline {filt}: {n} test cases pass")
results = {}
try:
    head = git("rev-parse", "--short", "HEAD").stdout.strip()
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}: {' '.join(only) or 'every mutant'}")
    subprocess.run(build, check=True, capture_output=True)
    for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
    for name in names:
        filt, edits = MUTANTS[name]
        texts = dict(originals)
        for f, old, new in edits:
            assert texts[f].count(old) == 1, (name, f, old)
            texts[f] = texts[f].replace(old, new)
        for f, _, _ in edits: (root / f).write_text(texts[f])
        b = subprocess.run(build, capture_output=True)
        for f, _, _ in edits: (root / f).write_text(originals[f])
        if b.returncode != 0:
            results[name] = "BUILD FAIL"
        else:
            t = subprocess.run(tests(filt), capture_output=True, text=True, errors="replace")
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
