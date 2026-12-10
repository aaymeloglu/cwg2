"""Mutation check for Stage 52 lane text: description= concatenated verbatim (#278) and the casualty report's
Turn / Ending Time lines (#257). Each mutant must fail a test under its filter.
Usage: mutate_s52_text.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s52_text.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

INI = "engine/src/assets/ini.cpp"
SCN = "engine/src/gamedata/scenario.cpp"
CMP = "engine/src/gamedata/campaign.cpp"
TS = "engine/src/gamedata/turn_schedule.cpp"
REP = "engine/src/shell/screens/report_screen.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"

F = "[stage52]"
A = "[stage52],[stage42]"

CONCAT = "        if (equalsIgnoreCase(e.key, key)) out += e.raw;\n"
RAW = "line.substr(line.find('=') + 1)});"
MUTANTS = {
    # #278: 00471f80 / 004a6980 strcat the raw text after '='
    "concat-space-separated": (F, [(INI, CONCAT,
        "        if (equalsIgnoreCase(e.key, key)) out += (out.empty() ? \"\" : \" \") + e.value;\n")]),
    "concat-trimmed": (F, [(INI, CONCAT, "        if (equalsIgnoreCase(e.key, key)) out += e.value;\n")]),
    "raw-keeps-cr": (F, [(INI, RAW, "line.substr(line.find('=') + 1) + \"\\r\"});")]),
    "scf-joined": (F, [(SCN, 'doc.concatenated("description")', 'doc.joined("description")')]),
    "cmp-joined": (F, [(CMP, 'doc.concatenated("description")', 'doc.joined("description")')]),
    # #257: 00470510's month-end reset (47053f), 004704a0's total - 1 steps, the day + 1 print, the 0x3dc gate
    "month-wrap-day-0": (A, [(TS, "        d.day = 1;\n", "        d.day = 0;\n")]),
    "step-total-times": (A, [(TS, "    for (int n = turn - 1; n > 0; --n) {\n", "    for (int n = turn; n > 0; --n) {\n")]),
    "day-not-plus-1": (F, [(TS, "std::to_string(d.day + 1)", "std::to_string(d.day)")]),
    "year-table-shifted": (F, [(TS, "std::to_string(kYears[d.yearIndex])", "std::to_string(kYears[d.yearIndex] - 1)")]),
    "year-unbounded-index": (F, [(TS, "d.yearIndex >= 0 && d.yearIndex < 6", "d.yearIndex >= 1 && d.yearIndex < 6")]),
    "time-wrong-column": (F, [(TS, "fieldStr(t, size_t(d.slot), 0)", "fieldStr(t, size_t(d.slot), 1)")]),
    "footer-both-modes": (F, [(REP, "    if (inputs_.mode == ReportMode::kMidBattle) {\n", "    if (true) {\n")]),
    "casualty-report-no-date": (F, [(BATTLE, "    in.endingDate = ending.date;\n", "")]),
    "casualty-report-no-time": (F, [(BATTLE, "    in.endingTime = ending.time;\n", "")]),
    "ending-not-drawn": (F, [(REP, "    f.drawText(fb, kLabelX, y + kRowPitch / 2 + kRowPitch * 3 / 2, endingTimeLine_, ink);\n", "")]),
    "ending-gap-one-pitch": (F, [(REP, "y + kRowPitch / 2 + kRowPitch * 3 / 2,", "y + kRowPitch / 2 + kRowPitch,")]),
    "ending-label-wording": (F, [(REP, '"Ending Time : " + inputs_.endingTime + " on "', '"Ending Time: " + inputs_.endingTime + " on "')]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s52_text.log"), "a")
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
