"""Mutation check for Stage 51 lane B: the Men Deserted / Men Surrendered tallies (#227) and the battle menu's
Hospital Report with its saved text (#193). Each mutant must fail a test under its filter.
Usage: mutate_s51_reports.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s51_reports.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

RETREAT = "engine/src/rules/retreat.cpp"
ROUT = "engine/src/rules/rout_flight.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
HOSP = "engine/src/shell/screens/hospital_report_screen.cpp"
SAVE = "engine/src/shell/save_file.cpp"
RUN = "engine/src/rules/campaign_run.cpp"

R = "[stage51],[stage44]"
H = "[stage51]"
S = "[stage51],[save],[stage39]"

TALLY = "    auto& tally = captureMode == WeaponCapture::kHalfMen ? state.losses.eliminated : state.losses.deserted;\n"
NOPATH = "        state.losses.deserted[size_t(side)] += unit.men;\n"
GATE = "            if (ctx.campaign && !campaignSideMenuRefused()) openHospitalReport(ctx);\n"
ENABLE = "    menuBar_.setEnabled(menu_cmd::kHospitalReport, ctx.campaign.has_value());\n"
TEXT = "    const std::string& text = ctx.campaign->report.text[size_t(campaignSideFlag())];\n"
ACCEL = "            case 'H':\n"
DONE = "    if (onDone_)\n        onDone_(ctx);\n"
WRITE0 = """        << "reporttext0=" << escapedStr(c.reportText[0]) << "\\n"\n"""
ESC_N = """            case '\\n': out += "\\\\n"; break;\n"""
UNESC_N = "        out += e == 'n' ? '\\n' :"
RESUME = "    run.report.text = saved.reportText;\n"
SAVEOF = "run.army,        run.report.text};"

MUTANTS = {
    # #227: 00498be0's adjacency split (498d4b / 498dbd) and 00497760's no-path add (497c03)
    "trapped-always-surrendered": (R, [(RETREAT, TALLY, "    auto& tally = state.losses.eliminated;\n")]),
    "trapped-always-deserted": (R, [(RETREAT, TALLY, "    auto& tally = state.losses.deserted;\n")]),
    "trapped-split-inverted": (R, [(RETREAT, TALLY, TALLY.replace("kHalfMen", "kEighthMen"))]),
    "nopath-to-surrendered": (R, [(ROUT, NOPATH, NOPATH.replace("deserted", "eliminated"))]),
    "nopath-other-side": (R, [(ROUT, NOPATH, NOPATH.replace("size_t(side)", "size_t(1 - side)"))]),
    # #193: the 0x9cd9 gates (4d234b, 4d2358), 0041f880's grey, Ctrl-H, the side's text, done's branch
    "menu-no-campaign-gate": (H, [(BATTLE, GATE, "            if (!campaignSideMenuRefused()) openHospitalReport(ctx);\n")]),
    "menu-no-side-gate": (H, [(BATTLE, GATE, "            if (ctx.campaign) openHospitalReport(ctx);\n")]),
    "menu-always-enabled": (H, [(BATTLE, ENABLE, "    menuBar_.setEnabled(menu_cmd::kHospitalReport, true);\n")]),
    "menu-never-enabled": (H, [(BATTLE, ENABLE, "    menuBar_.setEnabled(menu_cmd::kHospitalReport, false);\n")]),
    "text-other-side": (H, [(BATTLE, TEXT, TEXT.replace("size_t(campaignSideFlag())", "size_t(1 - campaignSideFlag())"))]),
    "no-ctrl-h": (H, [(BATTLE, ACCEL, "            case '\\x01':\n")]),
    "done-continues-interlude": (H, [(HOSP, DONE, "    if (false)\n        onDone_(ctx);\n")]),
    # The save: write, escape, read back, and the run conversions
    "save-text0-not-written": (S, [(SAVE, WRITE0, "")]),
    "save-newline-not-escaped": (S, [(SAVE, ESC_N, "")]),
    "save-newline-not-unescaped": (S, [(SAVE, UNESC_N, "        out += e == 'x' ? '\\n' :")]),
    "resume-drops-text": (S, [(RUN, RESUME, "")]),
    "saveof-drops-text": (S, [(RUN, SAVEOF, "run.army,        {}};")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s51_reports.log"), "a")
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
