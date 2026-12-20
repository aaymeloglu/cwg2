"""Mutation check for PR 2 of the counter-battery work: the scale-down formation test (#456) and the
counter-battery fire/impact pair (#308). Each mutant must fail a test under its filter.
Usage: mutate_duel2.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own Ninja build/. Mutants run in parallel without touching tracked sources.
Set CWG2_DATA to the CD corpus: the #456 oracle-dump case is [corpus] and would otherwise skip.
Results append to mutate_duel2.log."""
import concurrent.futures, datetime, json, pathlib, re, shlex, subprocess, sys, tempfile
from pathlib import Path

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COMBAT = "engine/src/rules/combat.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"

F456 = "[duel456],[duel11],[fire-terms],[extraction],[exchange2]"
F308 = "[duel308],[human11]"

GATE = "    if (context.scaleDownFlag && attacker.formation == 0) {\n"
RANGE = "        if (attackerWeaponRange > 1) firePowerD *= 0.1;\n"
CLS = "        if (attackerClass == 1 || attackerClass == 2) firePowerD *= (1.0 / 3.0);\n"
DUEL_FLAG = "        const FirePowerContext fire{.scaleDownFlag = true,\n"
PAIR = "    if (result.dispatch == CombatDispatch::kRangedMutual && result.counterBatteryFired) {\n"
GUN_HEX = "        const int gunHex = result.indirect ? result.indirect->finalHexId : result.defenderHexIdAtStart;\n"
LAMBDA = "        modalQueue_.emplace_back([this, unit = result.attackerIdx, from = gunHex, target = result.attackerHexIdAtStart]\n"
COUNTER = "                                 (AppContext&) { startRangedShot(unit, from, target, /*counterFire=*/true); });\n"
MIRROR = "        const bool unionSide = (model_.state.units[size_t(shot.unitIdx)].side == 1) != shot.counterFire;\n"
EMPLACE = "    rangedShot_.emplace(RangedShot{unitIdx, from, target, counterFire});\n"

MUTANTS = {
    # 465699, 4656c0 (004654d0) and 465986/465990, 4659a8..4659c5 (00465830): each factor needs formation 0
    "formation-test-dropped": (F456, [(COMBAT, GATE, "    if (context.scaleDownFlag) {\n")]),
    "formation-test-inverted": (F456, [(COMBAT, GATE, GATE.replace("== 0", "!= 0"))]),
    "range-factor-dropped": (F456, [(COMBAT, RANGE, "")]),
    "class-factor-dropped": (F456, [(COMBAT, CLS, "")]),
    # 48ee24: the counter-battery call passes the literal 1
    "duel-flag-off": (F456, [(COMBAT, DUEL_FLAG, DUEL_FLAG.replace("true", "false"))]),
    # 490e57..4911c7: the second pair after a Yes
    "no-counter-pair": (F308, [(SCREEN, PAIR, "    if (false) {\n")]),
    "counter-pair-always": (F308, [(SCREEN, PAIR, PAIR.replace(" && result.counterBatteryFired", ""))]),
    "counter-pair-aimed-hex": (F308, [(SCREEN, GUN_HEX, "        const int gunHex = result.defenderHexIdAtStart;\n")]),
    "counter-pair-reversed": (F308, [(SCREEN, LAMBDA, LAMBDA.replace("from = gunHex, target = result.attackerHexIdAtStart", "from = result.attackerHexIdAtStart, target = gunHex"))]),
    "counter-pair-unflagged": (F308, [(SCREEN, COUNTER, COUNTER.replace("/*counterFire=*/true", "/*counterFire=*/false"))]),
    "counter-flag-not-kept": (F308, [(SCREEN, EMPLACE, "    rangedShot_.emplace(RangedShot{unitIdx, from, target});\n")]),
    # 4910f4..49114a: the counter-battery muzzle is mirrored
    "muzzle-not-mirrored": (F308, [(SCREEN, MIRROR, MIRROR.replace(" != shot.counterFire", ""))]),
}

names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
log = open(pathlib.Path(__file__).with_name("mutate_duel2.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()

# fog-evidence/mutate.py's out-of-tree method: compile the mutated source beside the build and link it ahead of
# the library copy, so tracked sources are never edited and mutants run in parallel.
BUILD = root / "build"
subprocess.run(["cmake", "--build", str(BUILD), "--target", "cwg2_tests"], check=True, capture_output=True)
COMMANDS = json.loads((BUILD / "compile_commands.json").read_text())
LINK = shlex.split(subprocess.check_output(
    ["ninja", "-t", "commands", "cwg2_tests"], cwd=BUILD, text=True).splitlines()[-1].split(" && ")[1])

def baseline(filt):
    """The clean tree must pass with a non-empty match and no skip, or every 'killed' is vacuous."""
    exe = [str(BUILD / "cwg2_tests"), filt]
    ls = subprocess.run(exe + ["--list-tests"], capture_output=True, text=True, errors="replace").stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(exe, capture_output=True, text=True, errors="replace")
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r}"
    say(f"baseline {filt}: {n} test cases pass")

def run(name):
    filt, edits = MUTANTS[name]
    (file, _, _), = {(f, None, None) for f, _, _ in edits}
    entry, = (e for e in COMMANDS if Path(e["file"]).resolve() == (root / file).resolve())
    text = Path(entry["file"]).read_text()
    for _, old, new in edits:
        assert text.count(old) == 1, (name, old)
        text = text.replace(old, new)
    with tempfile.TemporaryDirectory(dir=BUILD) as directory:
        src = Path(directory) / Path(file).name
        src.write_text(text)
        obj = str(src.with_suffix(".o"))
        args = shlex.split(entry["command"])
        args[args.index("-o") + 1] = obj
        args[args.index(entry["file"])] = str(src)
        if subprocess.run(args, cwd=BUILD, capture_output=True).returncode != 0:
            return name, "BUILD FAIL"
        exe = str(src.with_suffix(".test"))
        link = LINK.copy()
        link[link.index("-o") + 1] = exe
        link.insert(link.index("-o"), obj)
        if subprocess.run(link, cwd=BUILD, capture_output=True).returncode != 0:
            return name, "LINK FAIL"
        t = subprocess.run([exe, filt], cwd=BUILD, capture_output=True, text=True, errors="replace")
        failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
        return name, (("killed by " + ", ".join(Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED")

head = subprocess.run(["git", "-C", str(root), "rev-parse", "--short", "HEAD"], capture_output=True,
                      text=True).stdout.strip()
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}: {' '.join(only) or 'every mutant'}")
for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
results = {}
with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
    for name, outcome in pool.map(run, names):
        results[name] = outcome
        say(f"{name}: {outcome}")
killed = sum(v.startswith("killed") for v in results.values())
say(f"{killed}/{len(results)} killed")
sys.exit(0 if killed == len(results) else 1)
