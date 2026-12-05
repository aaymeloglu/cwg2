"""Mutation check for Stage 42 lane D: the Armory's painter.
Each mutant must fail a test under its filter.
Usage: mutate_s42d.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a scratch worktree (never the lane's own) with its own build/, at lane D's branch (lane A's rules are seam stubs; the painter's
tests supply the derived values by hand). Results append to mutate_s42d.log. Run with CWG2_DATA set: the
corpus cases must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

PAINT = "engine/src/shell/screens/armory_paint.cpp"
F = "[stage42]"
OUTLINE = ("    if (pos == v.selectedCard) sprite(fb, kOutlineWhite, cx, cy);\n"
           "    else if (w == d.currentWeapon) sprite(fb, kOutlineRed, cx, cy);\n")
MUTANTS = {
    # deviation 23 (#216) reverted: the card's AP line reads HandtoHand, as the original's 4cd05e does
    "dev23-reverted": (F, [(PAINT, 'return {{{"R", range}, {"AP", power}}};',
                            'return {{{"R", range}, {"AP", handToHand}}};')]),
    # 004cc960: the selected card's white outline wins over the current gun's red
    "outline-red-over-white": (F, [(PAINT, OUTLINE,
                                    "    if (w == d.currentWeapon) sprite(fb, kOutlineRed, cx, cy);\n"
                                    "    else if (pos == v.selectedCard) sprite(fb, kOutlineWhite, cx, cy);\n")]),
    # 004cce60: the pips run right to left (singles at x, x-3, ..., then groups 5 apart)
    "pips-left-to-right": (F, [(PAINT, "++i, pen -= kPipSingleLeft)", "++i, pen += kPipSingleLeft)"),
                                (PAINT, "++i, pen -= kPipGroupLeft)", "++i, pen += kPipGroupLeft)")]),
    # 004cc300: the trade-in is yellow-green for zero or a refund, orange for a cost
    "trade-in-zero-orange": (F, [(PAINT, "t < 0 ? kOrangeDigitStripX : kGreenDigitStripX",
                                  "t <= 0 ? kOrangeDigitStripX : kGreenDigitStripX")]),
    # 004cd3c0: the corps and division strips draw in mode 0 only (4cd3d0, 4cd543)
    "strips-in-every-mode": (F, [(PAINT, "if (k == 2 || v.filter == ArmoryFilter::kChain) sprite(fb, kSlotStrip",
                                  "if (true) sprite(fb, kSlotStrip")]),
    # 004cd2b0's rating (bytes 4ce370): the health factor
    "sabre-no-health": (F, [(PAINT, "(double(sum) * 0.1) * (double(leader.health) * 0.010101010101010102)",
                             "(double(sum) * 0.1)")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s42d.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane D, seam stubs)")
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
