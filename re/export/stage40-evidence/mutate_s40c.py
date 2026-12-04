"""Mutation check for Stage 40 lane C: the battle-end vacate and fold, the flow, save version 7.
Each mutant must fail a test under its filter.
Usage: mutate_s40c.py <tree> [--merged] [mutant-name ...]   (no names: every mutant of the mode)
<tree> is a worktree with its own build/. Without --merged it is lane C's branch (lanes A and B are
seam stubs) and runs the STUB mutants. With --merged it is a merge of lanes A, B and C, where the
[stage40-merge] tests run, and it runs the MERGED mutants: the run-once rule and the parked Rng,
which no-op stubs cannot show. Results append to mutate_s40c.log. Run with CWG2_DATA set: the
corpus cases must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
merged = "--merged" in args
if merged: args.remove("--merged")
only = args

WB = "engine/src/rules/campaign_writeback.cpp"
RUN = "engine/src/rules/campaign_run.cpp"
FLOW = "engine/src/shell/campaign_flow.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
SAVE = "engine/src/shell/save_file.cpp"
SAVEH = "engine/src/shell/save_file.h"
RESTORE = "engine/src/shell/battle_restore.cpp"

F = "[stage40],[stage40-c],[stage39-c],[campaign-merge],[save]"
FM = "[stage40],[stage40-c],[stage40-merge],[campaign-merge]"
VAC_CMD = "        if (isMinted(state, org.commanderIdx)) org.commanderIdx = -1;\n"
VAC_POOL = "            if (isMinted(state, slot)) slot = -1;\n"
GATE = "    if (!save.leaderFieldsSaved) defaultStage40Fields(state, authored);\n"
RESUME = "        openResultScreen(ctx);  // sets the result screen's own cursor\n"
STUB = {
    # the vacate (004adf70's org pass; #189)
    "vacate-keeps-commander": (F, [(WB, VAC_CMD, "")]),
    "vacate-keeps-pool": (F, [(WB, VAC_POOL, "            (void)slot;\n")]),
    "vacate-any-leader": (F, [(WB, VAC_CMD, VAC_CMD.replace("isMinted(state, org.commanderIdx)", "org.commanderIdx >= 0"))]),
    # the fold's field set
    "fold-no-health": (F, [(WB, "    r.health = l.health;\n", "")]),
    "fold-no-rank": (F, [(WB, "    r.rankId = l.rankId;\n", "")]),
    "fold-no-home-org": (F, [(WB, "    r.commandId = l.homeOrgId;\n", "")]),
    "fold-no-org-name": (F, [(WB, "        r.name = o.name;  // the 640 rename\n", "")]),
    "fold-no-pool": (F, [(WB, "        for (size_t k = 0; k < r.leaderPool.size() && k < o.poolIdx.size(); ++k)\n"
                              "            post(r.leaderPool[k], b.poolIdx[k], o.poolIdx[k]);\n", "")]),
    # the idempotent fold: a post is written only where its index changed (lane A's fill folds back)
    "fold-writes-every-post": (F, [(WB, "        if (idx != builtIdx) id = leaderIdAt(state, idx);\n",
                                    "        (void)builtIdx;\n        id = leaderIdAt(state, idx);\n")]),
    # the mint append's own fields
    "mint-not-flagged": (F, [(WB, "        r.minted = true;\n", "        r.minted = false;\n")]),
    "mint-f9": (F, [(WB, "        r.f9 = 99;\n", "        r.f9 = 98;\n")]),
    "mint-f13": (F, [(WB, "        r.f13 = 0;\n", "        r.f13 = 1;\n")]),
    "mint-no-name": (F, [(WB, "    if (!l.name.empty()) r.name = l.name;\n", "")]),
    "fold-vacant-keeps-index": (F, [(WB, ".id : kNoneId;", ".id : leaderIdx;")]),
    "fold-no-mint-append": (F, [(WB, "        army.leaders.push_back(std::move(r));\n", "")]),
    # the flow
    "no-park-at-click-2": (F, [(BATTLE, "            c.campaign->endedBattle = endedBattle();\n", "")]),
    "battle-1-not-seeded": (F, [(FLOW, "    run.army = seedArmy(set.roster);\n", "")]),
    "choice-skips-battle-end": (F, [(FLOW, "    commitBattleChoice(*ctx.campaign, stem);\n    enterHospitalReport(ctx);\n",
                                     "    commitBattleChoice(*ctx.campaign, stem);\n    if (ctx.screens) ctx.screens->requestPhase(GamePhase::HospitalReport);\n")]),
    "battle-end-skips-vacate": (F, [(RUN, "    vacateStandIns(ended.state);", "    // vacateStandIns(ended.state);")]),
    # save version 7
    "v7-gate-off": (F, [(RESTORE, GATE, "")]),
    "v7-gate-always": (F, [(RESTORE, GATE, GATE.replace("!save.leaderFieldsSaved", "true"))]),
    # a file that holds the Stage 40 keys keeps them; one without them is defaulted, +0x84 derived
    "v6-keys-ignored": (F, [(SAVE, "        save.leaderFieldsSaved = save.version >= kFirstArmySaveVersion ||\n",
                             "        save.leaderFieldsSaved = save.version >= kFirstArmySaveVersion; (void)\n")]),
    "v6-no-derive": (F, [(RESTORE, "    deriveHomeOrgIds(state);\n", "")]),
    "v7-home-org-not-mutable": (F, [(RESTORE, "    authored.homeOrgId = saved.homeOrgId;\n", "")]),
    # the hospital report's done on a run with nothing to continue
    "empty-run-reaches-reload": (F, [(FLOW, "    if (!ctx.campaign->endedBattle) {\n", "    if (false) {\n")]),
    "v7-wounded-not-mutable": (F, [(RESTORE, "    authored.woundedThisBattle = saved.woundedThisBattle;\n", "")]),
    "army-not-written": (F, [(SAVE, '    writeNumberedSections(out, "armyorg", c.army.orgs, writeArmyOrg);\n', "")]),
    "battle-2-restores-from-files": (F, [(RESTORE, "campaign && campaign->battleNum > 0", "false")]),
    # the v6 refusal
    "v6-campaign-accepted": (F, [(SAVE, "            if (save.version < kFirstArmySaveVersion)\n                return fail(",
                                  "            if (false)\n                return fail(")]),
    "v6-is-the-army-version": (F, [(SAVEH, "kFirstArmySaveVersion = 7;", "kFirstArmySaveVersion = 6;")]),
}
MERGED = {
    # the run-once rule at resume: a battle end that also runs when a 651 save is resumed
    "battle-end-also-on-resume": (FM, [(BATTLE, RESUME, "        ctx.campaign->endedBattle = endedBattle();\n"
                                                        "        closeEndedBattle(*ctx.campaign);\n" + RESUME)]),
    # the parked Rng (plan, "RNG")
    "pass-draws-fresh-rng": (FM, [(RUN, "ended.inputs, ended.rng);", "ended.inputs, *std::make_unique<StdRng>(0));")]),
    "reload-draws-fresh-rng": (FM, [(FLOW, "loadArmyTables(paths), run.endedBattle->rng);", "loadArmyTables(paths), *std::make_unique<StdRng>(0));")]),
    "fold-before-pass": (FM, [(RUN, "    run.report = runHospitalPass(ended.state, run.army, ended.inputs, ended.rng);  // 004ab480\n    foldBattleIntoArmy(run.army, ended.state);\n",
                               "    foldBattleIntoArmy(run.army, ended.state);\n    run.report = runHospitalPass(ended.state, run.army, ended.inputs, ended.rng);  // 004ab480\n")]),
}
MUTANTS = MERGED if merged else STUB
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s40c.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} ({'merged A+B+C' if merged else 'lane C, seam stubs'})")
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
