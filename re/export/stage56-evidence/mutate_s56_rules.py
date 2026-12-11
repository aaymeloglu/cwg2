"""Mutation check for Stage 56 lane rules: the computer's Rest is silent and keeps Charge (#307, 0044cbf0) and
the unit-to-org join is last-match (#218, 00408b70). Each mutant must fail a test under its filter.
Usage: mutate_s56_rules.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s56_rules.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

BATTLE = "engine/src/shell/screens/battle_screen.cpp"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
SET = "engine/src/gamedata/game_set.cpp"
F = "[stage56]"

MUTANTS = {
    # #307: 44cc41 / 44cc9e test ai_IsAutoPlayEnabled() == 0
    "voice-every-seat": (F, [(BATTLE, "    if (humanHalf) input_.playUnitVoice(", "    input_.playUnitVoice(")]),
    "charge-reset-every-seat": (F, [(BATTLE, "    if (humanHalf) input_.resetCharge(", "    input_.resetCharge(")]),
    "half-inverted": (F, [(BATTLE, "const bool humanHalf = !aiControlsCurrentSide();", "const bool humanHalf = aiControlsCurrentSide();")]),
    "rest-no-voice": (F, [(BATTLE, "    if (humanHalf) input_.playUnitVoice(unitIdx, SoundFxAction::kRest);", "")]),
    "rest-no-charge-reset": (F, [(BATTLE, "    if (humanHalf) input_.resetCharge(model_.state.currentSide);", "")]),
    # 0044cda0 has no autoplay test: the computer's Dig In keeps its voice
    "digin-voice-gated": (F, [(INPUT, "    playUnitVoice(unitIdx, SoundFxAction::kDigin);",
        "    if (!model_.state.aiControlled[size_t(model_.state.currentSide)]) playUnitVoice(unitIdx, SoundFxAction::kDigin);")]),
    # #218: 408bfc..408c2e has no break
    "org-first-wins": (F, [(SET, "    r.orgIdToIndex_ = buildRecordIdIndex(r.orgs);",
        "    for (size_t i = 0; i < r.orgs.size(); ++i) r.orgIdToIndex_.emplace(r.orgs[i].id, int(i));")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s56_rules.log"), "a")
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
