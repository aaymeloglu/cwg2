"""Mutation check for #455: the friendly-hex click's 0045cd40 gate, its 0045bd70 feedback, and 0045bd70's
battery NOTICE (string 668) on both click kinds.
Each mutant must fail a test under [issue455]. Pattern: re/export/stage45-evidence/mutate_s45.py.
Usage: mutate_455.py <tree> [mutant-name ...]   (no names: every mutant). Results append to mutate_455.log."""
import datetime, os, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
BATTERY = ("    if (path.empty() && !silentRejection && !isRouted(sel) && sel.formation == 1 &&\n"
           "        weaponIntCol(sel, weapons_, \"Range\", 0) > 1) {\n")
def battery(cond):
    return f"    if ({cond}) {{\n"
OPEN = "            if (openPendingWithdrawal() || openPendingBatteryNotice(ctx)) return;\n"
HUMAN_ONLY = "        if (!model_.state.aiControlled[size_t(sel.side)]) pendingBatteryNotice_ = true;\n"
DEV_CLEAR = "    input_.clearBatteryNotice();  // no AppContext here to show it; the result's reason carries its text\n"
F = "[issue455]"
GATE = ("            if (hexId != model_.state.units[size_t(selIdx)].hexId &&\n"
        "                admitsAt(model_.state, selIdx, col, row, ruleTables(), /*fleeFlag=*/false))\n"
        "                issueMoveOrder(hexId);\n")

def gate(cond, call="issueMoveOrder(hexId)"):
    return f"            if ({cond})\n                {call};\n"

SELF = "hexId != model_.state.units[size_t(selIdx)].hexId"
ADMITS = "admitsAt(model_.state, selIdx, col, row, ruleTables(), /*fleeFlag=*/false)"
MUTANTS = {
    # 0045cd40 dropped: every friendly hex reaches 0045bd70, so a refused pair plays No sir.
    "pair-gate-dropped": (F, [(INPUT, GATE, gate(SELF))]),
    # 00415680 read on Flee (flag 1) instead of Move: the deployed battery's Unlimbered Flee admits.
    "flag-1-instead-of-0": (F, [(INPUT, GATE, gate(f"{SELF} && {ADMITS.replace('false', 'true')}"))]),
    # The pre-#455 port: only an in-range hex is ordered, so an unreachable one is inert.
    "inert-out-of-range": (F, [(INPUT, GATE, gate(f"{SELF} && {ADMITS} && moveRangePtr() && "
                                                 "moveRangePtr()->count(hexId)"))]),
    # 0045bd70 called with the feedback flag cleared, as for kind 0's deployed indirect unit.
    "feedback-flag-cleared": (F, [(INPUT, GATE, gate(f"{SELF} && {ADMITS}",
                                                    "issueMoveOrder(hexId, /*silentRejection=*/true)"))]),
    # No order at all.
    "never-ordered": (F, [(INPUT, GATE, "")]),
    # 0045bd70's battery arm (45be14..45be53) removed: No sir everywhere.
    "battery-arm-dropped": (F, [(INPUT, BATTERY, battery("false"))]),
    # Without the formation test (45be4a): a limbered battery out of reach gets the NOTICE.
    "battery-no-formation": (F, [(INPUT, BATTERY, battery(
        'path.empty() && !silentRejection && !isRouted(sel) && weaponIntCol(sel, weapons_, "Range", 0) > 1'))]),
    # Without the Range test (45be40): Infantry in line out of reach gets the NOTICE.
    "battery-no-range": (F, [(INPUT, BATTERY, battery(
        "path.empty() && !silentRejection && !isRouted(sel) && sel.formation == 1"))]),
    # The feedback flag ignored (416958's clear): a deployed indirect battery gets the NOTICE.
    "battery-flag-ignored": (F, [(INPUT, BATTERY, battery(
        'path.empty() && !isRouted(sel) && sel.formation == 1 && weaponIntCol(sel, weapons_, "Range", 0) > 1'))]),
    # Range > 0 in place of > 1 (45be40 jle): a deployed Range 1 battery gets the NOTICE.
    "battery-range-gt-0": (F, [(INPUT, BATTERY, battery(
        'path.empty() && !silentRejection && !isRouted(sel) && sel.formation == 1 && '
        'weaponIntCol(sel, weapons_, "Range", 0) > 0'))]),
    # The human-seat gate dropped: an AI seat's refusal stashes the NOTICE.
    "battery-ai-seat-stashes": (F, [(INPUT, HUMAN_ONLY, "        pendingBatteryNotice_ = true;\n")]),
    # devIssueMove keeps the NOTICE pending (no AppContext to show it).
    "dev-move-keeps-notice": (F, [(SCREEN, DEV_CLEAR, "")]),
    # The click never opens the pending NOTICE.
    "battery-notice-not-opened": (F, [(SCREEN, OPEN, "            if (openPendingWithdrawal()) return;\n")]),
}
names = only or list(MUTANTS)
originals = {f: (root / f).read_text() for n in names for f, _, _ in MUTANTS[n][1]}
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]

def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_455.log"), "a")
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
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):(\d+): FAILED", t.stdout, re.M)))
            results[name] = ("killed at " + ", ".join(f"{pathlib.Path(f).name}:{l}" for f, l in failed)
                             if t.returncode != 0 else "SURVIVED")
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
