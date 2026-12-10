"""Mutation check for Stage 47 lane B: the armed Charge's keep/clear gate on a refused attack (#153).
Each mutant must fail a test under its filter. Mutants run one after another in one tree (the
mutate_s45.py pattern: one build directory per tree).
Usage: mutate_s47_charge.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s47_charge.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

ELIG = "engine/src/rules/combat_eligibility.cpp"
ATTACK = "engine/src/shell/screens/battle_screen_attack.cpp"

F = "[charge-153]"

RANGED = "    if (ladder != LadderKind::kMelee) return false;  // 00490430 never writes DAT_004f4924\n"
NIGHT = "        case AttackRefusal::kNight:               // 4912c9\n"
NOT_WORTHY = "        case AttackRefusal::kNotWorthy:           // 491416 (004651c0), 49143d (00464e50)\n"
CLEARS = "        case AttackRefusal::kChargeLosingHeart:   // 491477\n"
REFUSED = "        case AttackRefusal::kChargeRefused:       // 491477 (00464a70 != 0)\n"
ARMED = "    const bool armed = chargeArmed(side);\n"
INDIRECT = "    const BattleUnit& sel = model_.state.units[size_t(unitIdx)];\n    // 00490430 never writes DAT_004f4924"
DECLINE = ("        return rejectLadderRefusal(pending.attackerAtRequest.side, LadderKind::kMelee,\n"
           "                                   attackRefusal(AttackRefusal::kChargeRefused));\n")

MUTANTS = {
    # refusalDisarmsCharge: the ladder test and the code table
    "ranged-ladder-clears": (F, [(ELIG, RANGED, "")]),
    "night-keeps": (F, [(ELIG, NIGHT, "")]),
    "notworthy-keeps": (F, [(ELIG, NOT_WORTHY, "")]),
    "code6-clears": (F, [(ELIG, CLEARS, CLEARS + "        case AttackRefusal::kChargeNoSupply:\n")]),
    # Review follow-up: the code-5 and code-7 entries, and the kept codes 3 and -1 (the table test)
    "code5-keeps": (F, [(ELIG, REFUSED, "")]),
    "code7-keeps": (F, [(ELIG, CLEARS, "")]),
    "code3-clears": (F, [(ELIG, CLEARS, CLEARS + "        case AttackRefusal::kNoSupply:\n")]),
    "flank-decline-clears": (F, [(ELIG, CLEARS, CLEARS + "        case AttackRefusal::kNoSafeFallback:\n")]),
    # The shell: the old entry clears, and the declined 0x70 confirm
    "order-entry-clear-restored": (F, [(ATTACK, ARMED, ARMED + "    clearChargeArmed(side);\n")]),
    "indirect-entry-clear-restored": (F, [(ATTACK, INDIRECT, INDIRECT.replace(
        "\n    // 00490430", "\n    clearChargeArmed(sel.side);\n    // 00490430"))]),
    "declined-confirm-keeps": (F, [(ATTACK, DECLINE,
        "        return rejectAttackPlan(attackRefusal(AttackRefusal::kChargeRefused));\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s47_charge.log"), "a")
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
            cases = sorted({c for c in re.findall(r"^-{79}\n(.+)\n", t.stdout, re.M) if not c.startswith("/")})
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed) +
                             (" (" + "; ".join(c[:60] for c in cases) + ")" if cases else "")
                             ) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
