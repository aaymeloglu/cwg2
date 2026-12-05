"""Mutation check for Stage 44 lane B: the flee state's build and save, and the rout notices' display (#45).
Each mutant must fail a test under its filter.
Usage: mutate_s44b.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s44b.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

STATE = "engine/src/rules/battle_state.cpp"
SAVE = "engine/src/shell/save_file.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"

F = "[stage44]"

MODE = "int loadedFleeMode(int raw) { return raw >= 0 && raw <= 2 ? raw : 0; }\n"
TARGET = "int loadedFleeTarget(int raw) { return raw >= 0 && raw <= 9999 ? raw : kNoFleeTarget; }\n"
READ_TARGET = '    u.fleeTargetHexId = readInt(sec, "fleetarget", u.fleeTargetHexId);\n'
READ_MODE = '    u.fleeMode = readInt(sec, "fleemode", u.fleeMode);\n'
VALIDATE = "            require(unit.fleeMode >= 0 && unit.fleeMode <= 2 &&\n"
PRES = "engine/src/rules/presentation.cpp"
ROUT_Q = "    queueRoutNotices(result.routNotices);\n"
WITHDREW = "    if (result.attackerOutcomeKind == CombatOutcomeKind::kRetreat) modalQueue_.push_back(kAttackersWithdrewText);\n"
RETREAT28 = "    if (result.defenderRetreated) modalQueue_.push_back(kDefenderRetreatedText);\n"
SPLIT = ("    {\n"
         "        std::vector<RoutNotice> d, a;\n"
         "        for (const RoutNotice& n : result.routNotices) (n.side == model_.state.currentSide ? a : d).push_back(n);\n"
         "        queueRoutNotices(d);\n" + WITHDREW + "        queueRoutNotices(a);\n"
         "    }\n")
ARRIVALS = ("    if (const std::string msg = buildArrivalMessage(result.arrivals); !msg.empty())\n"
            "        modalQueue_.push_back(msg);\n")
SWEEP = ("    queueRoutNotices(sweepRoutNotices_);\n"
         "    sweepRoutNotices_.clear();\n"
         "\n"
         "    // (3) the NEW side's own start-half arrivals.\n")
WARNING = "        case kWarningTitleId: return kWarningTitleText;\n"
BODY167 = "        case kRoutNoPathId: return kRoutedMoveRefusal;\n"
GATE = "        if (!aiControlsCurrentSide() || modalQueuePurpose_ == ModalQueuePurpose::kSweepBattleEnd) return;\n"
END_EMPTY = "    if (modalQueue_.empty()) return false;\n"
E70 = "        model_.set.map, result.attackerOutcomeKind == CombatOutcomeKind::kRout ? result.defenderHexIdAtStart\n"
TITLE_SET = "    if (!next.title.empty()) box->setTitle(next.title);\n"
CLIP_KIND = "        return kind == CombatOutcomeKind::kRout && !fled(unitIdx) ? CombatOutcomeKind::kNone : kind;\n"
FLED_EXIT = "            return f.exit == RoutExit::kFled && f.unitIdx == unitIdx;\n"
PRESENT_EXIT = "        if (f.exit != RoutExit::kFled || f.unitIdx < 0 || size_t(f.unitIdx) >= model_.state.units.size()) continue;\n"
CENTRE = "        centerCameraOnHex(f.fromHexId);\n"
RAN = "        if (f.stopHexId == kNoFleeTarget || f.stopHexId == f.fromHexId) continue;\n"
VOICE = "        input_.playUnitVoice(f.unitIdx, SoundFxAction::kRout);\n"
FOLLOW = "        recenterCameraIfHexOutsideViewport(f.toHexId);\n"
ATTACK_PRESENT = "    presentRoutFlights(result.routFlights);\n"
MUTANTS = {
    # B1: 00405ff0 clamps f30 to 0..2 (else 0) and f34 to 0..9999 (else 99999)
    "f30-clamp-dropped": (F, [(STATE, MODE, "int loadedFleeMode(int raw) { return raw; }\n")]),
    "f34-range-unbounded": (F, [(STATE, TARGET, TARGET.replace("raw >= 0 && raw <= 9999", "raw >= 0"))]),
    # B2: an old save reads (0, 99999); the port's file rejects values outside the domains
    "save-target-default-0": (F, [(SAVE, READ_TARGET, READ_TARGET.replace("u.fleeTargetHexId)", "0)"))]),
    "save-mode-not-read": (F, [(SAVE, READ_MODE, "")]),
    "save-domain-unchecked": (F, [(SAVE, VALIDATE, "            require(true ||\n")]),
    # B4: the notices, their titles and their place in the queue
    "dropped-attack-notices": (F, [(BATTLE, ROUT_Q, "")]),
    "dropped-sweep-notice": (F, [(BATTLE, SWEEP, "\n    // (3) the NEW side's own start-half arrivals.\n")]),
    "withdrawal-before-rout-notices": (F, [(BATTLE, ROUT_Q + WITHDREW, WITHDREW + ROUT_Q)]),
    "withdrawal-before-trapped": (F, [(BATTLE, ROUT_Q + WITHDREW, ROUT_Q), (BATTLE, RETREAT28, RETREAT28 + WITHDREW)]),
    "side-split-restored": (F, [(BATTLE, ROUT_Q + WITHDREW, SPLIT)]),
    "sweep-notices-after-arrivals": (F, [(BATTLE, SWEEP, "\n    // (3) the NEW side's own start-half arrivals.\n"),
                                         (BATTLE, ARRIVALS, ARRIVALS + "    queueRoutNotices(sweepRoutNotices_);\n")]),
    "wrong-title-383": (F, [(PRES, WARNING, "        case kWarningTitleId: return kNoticeTitleText;\n")]),
    "wrong-body-167": (F, [(PRES, BODY167, "        case kRoutNoPathId: return kRoutFledText;\n")]),
    "title-not-set": (F, [(BATTLE, TITLE_SET, "")]),
    "sweep-end-ai-answers": (F, [(BATTLE, GATE, "        if (!aiControlsCurrentSide()) return;\n")]),
    "sweep-end-notice-skipped": (F, [(BATTLE, END_EMPTY, "    if (true) { modalQueue_.clear(); return false; }\n")]),
    # the Rout clip's e70 terrain (497cdc)
    "attacker-rout-clip-own-hex": (F, [(BATTLE, E70, E70.replace("result.defenderHexIdAtStart\n", "result.attackerHexIdAtStart\n"))]),
    # B5: the flight's presentation over RoutFlight
    "rout-clip-every-kRout": (F, [(BATTLE, CLIP_KIND, "        return kind;\n")]),
    "rout-clip-any-exit": (F, [(BATTLE, FLED_EXIT, "            return f.unitIdx == unitIdx;\n")]),
    "removal-presented": (F, [(BATTLE, PRESENT_EXIT, PRESENT_EXIT.replace("f.exit != RoutExit::kFled || ", ""))]),
    "camera-not-centred": (F, [(BATTLE, CENTRE, "")]),
    "voice-own-hex-stop": (F, [(BATTLE, RAN, "        if (f.stopHexId == kNoFleeTarget) continue;\n")]),
    "voice-dropped": (F, [(BATTLE, VOICE, "")]),
    "camera-not-following": (F, [(BATTLE, FOLLOW, "")]),
    "attack-flights-unpresented": (F, [(BATTLE, ATTACK_PRESENT, "")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s44b.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane B)")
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
