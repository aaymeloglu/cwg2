"""Mutation check for Stage 42 lane A: the Armory's logic (stock, lists, cards, purchase, dismissal),
the year walk, the fight marks and growth's mirror. Each mutant must fail a test under its filter.
Usage: mutate_s42a.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s42a.log. Run with CWG2_DATA set:
the corpus cases must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

ARM = "engine/src/rules/armory.cpp"
LR = "engine/src/rules/leader_replacement.cpp"
GROW = "engine/src/rules/campaign_growth.cpp"
TS = "engine/src/gamedata/turn_schedule.cpp"
RUN = "engine/src/rules/campaign_run.cpp"

F = "[stage42]"
MUTANTS = {
    # 004ae460: the 00475280 ceiling, not a truncation (capture 47's 9.1 -> 10)
    "stock-truncates": (F, [(ARM, "stock[i] = ceilAwaySlack(n * w.avail[size_t(yearIndex)] * kAvailScale);",
                             "stock[i] = int(n * w.avail[size_t(yearIndex)] * kAvailScale);")]),
    # the filters' classes, by name
    "filters-swap-classes": (F, [(ARM, "case ArmoryFilter::kSpecialist: return orgClass(orgs[i], unitTypes) == 3;",
                                  "case ArmoryFilter::kSpecialist: return orgClass(orgs[i], unitTypes) == 7;")]),
    # the f24 test in the lists and the stock count
    "lists-ignore-f24": (F, [(ARM, "return o.orgLevel == kBrigade && o.f24 != 0;", "return o.orgLevel == kBrigade;")]),
    # 004cf560's refusal is money + t < 0 (jns): exactly 0 is allowed
    "purchase-refuses-zero": (F, [(ARM, "if (money + t < 0) return", "if (money + t <= 0) return")]),
    # the cards' current-weapon arm (listed at stock 0)
    "cards-no-current": (F, [(ARM, "&& inStock) || int(i) == cur)", "&& inStock) || false)")]),
    # the f18 switch: at the chain's apply, and at the Armory's call
    "f18-switch-ignored": (F, [(LR, "writeF18 ? Apply::kCommanderAndEmptyF18 : Apply::kCommanderAndUnit",
                                "Apply::kCommanderAndEmptyF18")]),
    "dismiss-writes-f18": (F, [(ARM, "fillOrgCommand(ended.state, orgIdx, ended.rng, /*writeF18=*/false);",
                                "fillOrgCommand(ended.state, orgIdx, ended.rng, /*writeF18=*/true);")]),
    # the dismissed gate, and the flag it reads
    "gate-ignores-dismissed": (F, [(ARM, "return size_t(orgIdx) >= run.report.orgDeltas.size() || !run.report.orgDeltas[size_t(orgIdx)].dismissed;",
                                    "return true;")]),
    "dismissed-not-set": (F, [(ARM, "    run.report.orgDeltas[size_t(orgIdx)].dismissed = true;\n", "")]),
    # growth's mirror into the parked state (plan ruling 3)
    "mirror-misses-u7": (F, [(GROW, "        l.u7 = grown.u7;\n", "")]),
    # 004ae240's zeroing
    "marks-not-zeroed": (F, [(ARM, "    for (OrgRecord& o : orgs) o.f24 = 0;\n", "")]),
    # 00470510's month end: day reaching monthDays[month]
    "year-walk-day-late": (F, [(TS, "if (++day < (month >= 0", "if (++day <= (month >= 0")]),
    # the fight flags rebuilt at the battle end (A2's site)
    "close-skips-fight-flags": (F, [(RUN, "    rebuildFightFlags(run.army.orgs, ended.state, ended.inputs.scenarioLevel);\n", "")]),
    # ... and before the write-back's 004ae1d0 and the scale-3 OR (zero -> marks -> write-back -> OR)
    "fight-flags-after-writeback": (F, [(RUN, "    rebuildFightFlags(run.army.orgs, ended.state, ended.inputs.scenarioLevel);\n"
                                              "    ended.growthMen = writeBackUnits(run.army, ended.state, ended.inputs.scenarioLevel);  // 004adf70 units\n",
                                         "    ended.growthMen = writeBackUnits(run.army, ended.state, ended.inputs.scenarioLevel);  // 004adf70 units\n"
                                         "    rebuildFightFlags(run.army.orgs, ended.state, ended.inputs.scenarioLevel);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s42a.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane A)")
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
