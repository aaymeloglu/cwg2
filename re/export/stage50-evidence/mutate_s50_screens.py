"""Mutation check for Stage 50 lane C (screens): the result screen's cursor (#183) and the briefing's
description fallback and File not found notice (#187). Each mutant must fail a test under its filter.
Usage: mutate_s50_screens.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s50_screens.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

CURSOR = "engine/src/ui/cursor.cpp"
REPORT = "engine/src/shell/screens/report_screen.cpp"
BRIEF = "engine/src/shell/screens/briefing_screen.cpp"
END = "engine/src/shell/screens/campaign_end_screen.cpp"

F = "*Stage 50*"

DEF17 = "{0x17, 0x16}"
DEF11 = "{0x11, 0x0e},"
MISS = "    return kCursorShapeDefs[0].frame;\n"
SIDE = "    if (side == 0) return outcome < 3 ? 0x19 : 0x17;\n"
UNION = "    return outcome < 3 ? 0x1f : 0x21;\n"
DRAW = "    if (outcome == 3) return 0x27;\n"
CONFREL = "    return confWon ? 1 : 5;\n"
MID = "    if (mode == ReportMode::kMidBattle) return 0;\n    // 0042d020"
SET = "ctx.cursor->setShape(cursorFrame(inputs_.mode, inputs_.grade, inputs_.side));"
END_SET = "        ctx.cursor->setShape(SpriteCursor::frameForCursorId(cursorId));\n"
CMP_DESC = "/*campaignText=*/true, c.description}"
EMPTY_CMP = "    bool notFound = shown_.campaignText && shown_.ftdName.empty();\n"
CATCH = "            notFound = true;\n"
NOTICE = "    if (notFound && ctx.screens) ctx.screens->showNotice("
FALLBACK = "    if (!ftdLoaded_) text = shown_.description;\n"
NOSCROLL = "    if (!ftdLoaded_) return 0;\n"

MUTANTS = {
    # g_CursorShapeDefs (0044f3f0) and the lookup (0044e8b0)
    "def-0x17-wrong-frame": (F, [(CURSOR, DEF17, "{0x17, 0x15}")]),
    "def-duplicate-second-wins": (F, [(CURSOR, DEF11, "")]),
    "lookup-miss-returns-id": (F, [(CURSOR, MISS, "    return id;\n")]),
    # [0x583b40] by outcome and side (0042d020, 004019b0)
    "cursor-side-swapped": (F, [(REPORT, SIDE, SIDE.replace("side == 0", "side == 1"))]),
    "cursor-conf-win-defeat-swapped": (F, [(REPORT, SIDE, SIDE.replace("0x19 : 0x17", "0x17 : 0x19"))]),
    "cursor-union-win-defeat-swapped": (F, [(REPORT, UNION, UNION.replace("0x1f : 0x21", "0x21 : 0x1f"))]),
    "cursor-draw-id": (F, [(REPORT, DRAW, DRAW.replace("0x27", "0x26"))]),
    "result-outcome-inverted": (F, [(REPORT, CONFREL, CONFREL.replace("1 : 5", "5 : 1"))]),
    "cursor-casualty-report-sabre": (F, [(REPORT, MID, "    // 0042d020")]),
    "cursor-not-set": (F, [(REPORT, SET, "ctx.cursor->setShape(0);")]),
    "campaign-end-keeps-hand": (F, [(END, END_SET, "        (void)cursorId;\n        ctx.cursor->setShape(0);\n")]),
    # 00449550 / 004496e0 / 00483a60
    "fallback-dropped": (F, [(BRIEF, FALLBACK, "")]),
    "fallback-on-empty-ftd": (F, [(BRIEF, FALLBACK, "    if (!ftdLoaded_ || text.empty()) text = shown_.description;\n")]),
    "fallback-scrolls": (F, [(BRIEF, NOSCROLL, "")]),
    "fallback-cmp-uses-scf-description": (F, [(BRIEF, CMP_DESC, "/*campaignText=*/true, info.shortDescription}")]),
    "notice-dropped": (F, [(BRIEF, NOTICE, NOTICE.replace("notFound &&", "false &&"))]),
    "notice-not-on-failed-open": (F, [(BRIEF, CATCH, "            ;\n")]),
    "empty-scf-text-read": (F, [(BRIEF, EMPTY_CMP, "    bool notFound = shown_.ftdName.empty();\n")]),
    "empty-cmp-text-skipped": (F, [(BRIEF, EMPTY_CMP, "    bool notFound = false;\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s50_screens.log"), "a")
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
