"""Mutation check for Stage 57 lane rally: the computer's Rally of a routed unit (#302): the 475bf2 / 436274
gate split, the 0x70 answer shared with the computer's paid Charge (own pool, DEVIATION; the rounded asked
cost; strictly greater), the silent result notice, and the human question's shown cost. Each mutant must fail a test under its filter.
Usage: mutate_s57_rally.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s57_rally.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

DRIVER = "engine/src/shell/screens/ai_turn_driver.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
ORD = "engine/src/rules/orders.cpp"
ATTACK = "engine/src/shell/screens/battle_screen_attack.cpp"
F = "[stage57]"

MUTANTS = {
    # 475bf2: the selectable test before the 475c36 rewrite
    "selectable-ignored": (F, [(DRIVER, "            !screen_.aiUnitSelectable(order.unitNum))", "            false)")]),
    # 475b6f..475bce / 436274: the redirect path rewrites before any selectable test
    "redirect-ignored": (F, [(DRIVER, "        if (!redirectsBeforeSelectable(order.action, unitClassOf(*unit, unitTypes_)) &&",
                                      "        if (true &&")]),
    "redirect-no-6": (F, [(DRIVER, "        case 6: case 7: case 9: case 0xa:", "        case 7: case 9: case 0xa:")]),
    "redirect-no-9": (F, [(DRIVER, "        case 6: case 7: case 9: case 0xa:", "        case 6: case 7: case 0xa:")]),
    "redirect-no-0xa": (F, [(DRIVER, "        case 6: case 7: case 9: case 0xa:", "        case 6: case 7: case 9:")]),
    "redirect-no-7": (F, [(DRIVER, "        case 6: case 7: case 9: case 0xa:", "        case 6: case 9: case 0xa:")]),
    "redirect-3-no-class-0xb": (F, [(DRIVER, "case 2: case 3: case 4: case 5: case 6: case 0xb: case 0xc:",
                                             "case 2: case 3: case 4: case 5: case 6: case 0xc:")]),
    "redirect-3-no-class-2": (F, [(DRIVER, "case 2: case 3: case 4: case 5: case 6: case 0xb: case 0xc:",
                                           "case 3: case 4: case 5: case 6: case 0xb: case 0xc:")]),
    "redirect-3-no-class-5": (F, [(DRIVER, "case 2: case 3: case 4: case 5: case 6: case 0xb: case 0xc:",
                                           "case 2: case 3: case 4: case 6: case 0xb: case 0xc:")]),
    "redirect-3-every-class": (F, [(DRIVER, "                default:\n                    return false;\n            }",
                                            "                default:\n                    return true;\n            }")]),
    # 00476e60's prologue: only the current player's unit
    "side-check-dropped": (F, [(DRIVER, "        if (unit->side != state.currentSide) return;  // 00476e60's prologue, either path\n", "")]),
    # #116's select-only gate (the old behaviour)
    "no-rally": (F, [(DRIVER, "        if (screen_.aiSelectUnit(order.unitNum)) screen_.aiRally(ctx, order.unitNum);",
                              "        screen_.aiSelectUnit(order.unitNum);")]),
    # 477799..4777cd, ruled: the own side's pool, sar 2, strictly greater; the Rally asks the rounded cost
    "pool-confederate": (F, [(ORD, "    const int pool = state.moralePool[size_t(side)];",
                                   "    const int pool = state.moralePool[0];")]),
    "rally-pool-confederate": (F, [(ORD, "    return computerAcceptsMoraleSpend(state, state.units[size_t(unitIdx)].side, plan.askedCost);",
                                         "    return computerAcceptsMoraleSpend(state, 0, plan.askedCost);")]),
    "charge-pool-confederate": (F, [(ATTACK, "        if (computerAcceptsMoraleSpend(model_.state, side, plan.cost))",
                                             "        if (computerAcceptsMoraleSpend(model_.state, 0, plan.cost))")]),
    "answer-ge": (F, [(ORD, "    return (pool >> 2) > cost;", "    return (pool >> 2) >= cost;")]),
    "answer-quarter-dropped": (F, [(ORD, "    return (pool >> 2) > cost;", "    return pool > cost;")]),
    "asked-is-estimate": (F, [(ORD, "state.units[size_t(unitIdx)].side, plan.askedCost);", "state.units[size_t(unitIdx)].side, plan.cost);")]),
    "asked-truncated": (F, [(ORD, "    plan.askedCost = roundHalfAway(double(unit.men * plan.rollsUsed) * 0.1);",
                                  "    plan.askedCost = unit.men * plan.rollsUsed / 10;")]),
    # 463c7b / 463d58: the human question shows the asked cost
    "question-shows-estimate": (F, [(BATTLE, "kRallyConfirmSuccessFormat, req->plan.askedCost);", "kRallyConfirmSuccessFormat, req->plan.cost);")]),
    "failure-question-shows-estimate": (F, [(BATTLE, "req->unitName.c_str(), req->plan.askedCost);", "req->unitName.c_str(), req->plan.cost);")]),
    "always-yes": (F, [(BATTLE, "    if (!computerAcceptsRally(model_.state, unitIdx, req->plan)) return;", "")]),
    # 0044c850's notice is audience 0: silent on the computer's turn
    "result-notice-shown": (F, [(BATTLE, "    commitRally(ctx, *req, /*showResult=*/false);", "    commitRally(ctx, *req, /*showResult=*/true);")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s57_rally.log"), "a")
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
