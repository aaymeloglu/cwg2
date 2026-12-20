"""Mutation check for #455: the friendly-hex click's 0045cd40 gate, its 0045bd70 feedback, 0045bd70's
battery NOTICE (string 668) on both click kinds, its routed NOTICE (string 167), and 004161e0's unspotted
kind-2 flag clear and 416b7a fall-through (audit round).
Each mutant must fail a test under [issue455]. Pattern: re/export/stage45-evidence/mutate_s45.py.
Usage: mutate_455.py <tree> [mutant-name ...]   (no names: every mutant). Results append to mutate_455.log."""
import datetime, os, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
ELIG = "engine/src/rules/combat_eligibility.cpp"
UNSEEN_OK = "    } else if (state.units[size_t(occupants[0])].side == attacker.side) {\n"
BATTERY = ("    if (path.empty() && !silentRejection && sel.formation == 1 &&\n"
           "        weaponIntCol(sel, weapons_, \"Range\", 0) > 1) {\n")
def battery(cond):
    return f"    if ({cond}) {{\n"
OPEN = "            if (openPendingWithdrawal() || openPendingMoveNotice(ctx)) return;\n"
HUMAN_ONLY = "    if (!model_.state.aiControlled[size_t(unit.side)]) pendingMoveNotice_ = body;\n"
DEV_CLEAR = "    input_.clearMoveNotice();  // no AppContext here to show it; the result's reason carries its text\n"
SILENT = "    const bool silentRejection = sel->formation == 1 && (indirect || unseenEnemy);\n"
FALL = ("    if (moved.ok || withdrawalPending() || (!indirect && !unseenEnemy) || "
        "sel->side != model_.state.currentSide)\n")
ROUTED = ("    if (isRouted(sel)) {\n        stashMoveNotice(sel, kRoutedMoveRefusal);\n"
          "        return {false, kRoutedMoveRefusal};\n    }\n")
DEFER = "    if (pendingMoveNotice_) {\n        deferredAttackHex_ = hexId;\n        return std::nullopt;\n    }\n"
RUN_DEFER = ("            if (const std::optional<AttackResult> atk = input_.takeDeferredAttack()) "
             "dispatchAttackOutcome(ctx, atk);\n")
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
        'path.empty() && !silentRejection && weaponIntCol(sel, weapons_, "Range", 0) > 1'))]),
    # Without the Range test (45be40): Infantry in line out of reach gets the NOTICE.
    "battery-no-range": (F, [(INPUT, BATTERY, battery(
        "path.empty() && !silentRejection && sel.formation == 1"))]),
    # The feedback flag ignored (416958's clear): a deployed indirect battery gets the NOTICE.
    "battery-flag-ignored": (F, [(INPUT, BATTERY, battery(
        'path.empty() && sel.formation == 1 && weaponIntCol(sel, weapons_, "Range", 0) > 1'))]),
    # Range > 0 in place of > 1 (45be40 jle): a deployed Range 1 battery gets the NOTICE.
    "battery-range-gt-0": (F, [(INPUT, BATTERY, battery(
        'path.empty() && !silentRejection && sel.formation == 1 && '
        'weaponIntCol(sel, weapons_, "Range", 0) > 0'))]),
    # The human-seat gate dropped: an AI seat's refusal stashes the NOTICE.
    "battery-ai-seat-stashes": (F, [(INPUT, HUMAN_ONLY, "    pendingMoveNotice_ = body;\n")]),
    # devIssueMove keeps the NOTICE pending (no AppContext to show it).
    "dev-move-keeps-notice": (F, [(SCREEN, DEV_CLEAR, "")]),
    # The click never opens the pending NOTICE.
    "battery-notice-not-opened": (F, [(SCREEN, OPEN, "            if (openPendingWithdrawal()) return;\n")]),
    # Audit A: 416901 je 41693c ignored, so the flag clears only for Indirect? (line Infantry plays No sir).
    "silent-ignores-unseen": (F, [(INPUT, SILENT,
                                   "    const bool silentRejection = sel->formation == 1 && indirect;\n")]),
    # The unspotted clear without 41693c's formation test (formation-0 Infantry goes silent).
    "silent-unseen-any-formation": (F, [(INPUT, SILENT, "    const bool silentRejection = "
                                         "(sel->formation == 1 && indirect) || unseenEnemy;\n")]),
    # 416baa je 416be5 ignored: a direct weapon's failed move on an unspotted kind 2 stops.
    "fallthrough-ignores-unseen": (F, [(INPUT, FALL, FALL.replace("(!indirect && !unseenEnemy)", "!indirect"))]),
    # 416bdb ignored: every failed move attacks, an empty hex's too.
    "fallthrough-everyone": (F, [(INPUT, FALL, FALL.replace(" || (!indirect && !unseenEnemy)", ""))]),
    # Audit B: 0045bd70's routed arm (45bda9..45bdc4) dropped: No sir and the hint instead.
    "routed-arm-dropped": (F, [(INPUT, ROUTED, "")]),
    # The routed arm made to respect the feedback flag: a flag-cleared routed unit gets nothing.
    "routed-arm-respects-flag": (F, [(INPUT, ROUTED, ROUTED.replace("isRouted(sel)", "isRouted(sel) && !silentRejection"))]),
    # The routed arm plays No sir as well.
    "routed-arm-plays-no-sir": (F, [(INPUT, ROUTED, ROUTED.replace(
        "        stashMoveNotice", "        rejectHint(kRoutedMoveRefusal, \"No, sir\");\n        stashMoveNotice"))]),
    # The 416b7a attack dropped when a NOTICE shows.
    "deferred-attack-dropped": (F, [(INPUT, DEFER, "    if (pendingMoveNotice_) return std::nullopt;\n")]),
    # The 416b7a attack issued at once under the NOTICE (the click handler then drops its outcome).
    "deferred-attack-not-held": (F, [(INPUT, DEFER, "")]),
    # The held attack never run after the NOTICE.
    "deferred-attack-not-run": (F, [(SCREEN, RUN_DEFER, "")]),
    # #335's port-only gate restored: an unseen enemy is refused before the ladder.
    "unseen-target-refused": (F, [(ELIG, UNSEEN_OK, UNSEEN_OK.replace(
        ") {", " ||\n               (!allowEmptyTarget && !state.unitVisible(occupants[0]))) {"))]),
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
