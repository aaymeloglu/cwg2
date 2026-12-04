"""Mutation check for Stage 39 lane A: the campaign advance (004a6590 / 004aa150 / 0042d020), the column mirror,
the history and grade (004aa710, 004019b0), the #179 cell, and the version-6 campaign save and its restore.
Each mutant must fail a [stage39] test.
Usage: mutate_s39a.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or a corpus case skips (the baseline refuses a skip).
Results append to mutate_s39a.log.
Not a mutant: the #180 totals reset. startCampaign builds a new CampaignRun, so there is no clearing statement to
remove; the reset is structural (and checked by the startCampaign test)."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
RUN = "engine/src/rules/campaign_run.cpp"
CMP = "engine/src/gamedata/campaign.cpp"
SAVE = "engine/src/shell/save_file.cpp"
LOAD = "engine/src/shell/screens/load_save_screen.cpp"
DRIVER = "engine/src/shell/headless_battle.cpp"

SCAN = "    for (size_t r = marker->firstRow; r < run.table.rows.size() && !row; ++r)\n"
F = "[stage39]"
MUTANTS = {
    "column-not-mirrored": (F, [(RUN, "return playerSide == 0 ? playerTier : 6 - playerTier;", "return playerTier;")]),
    "draw-lost": (F, [(RUN, "side == 0 ? column <= 3 : column >= 3;", "side == 0 ? column < 3 : column > 3;")]),
    "won-side-swapped": (F, [(RUN, "side == 0 ? column <= 3 : column >= 3;", "side != 0 ? column <= 3 : column >= 3;")]),
    "no-ec-first-token": (F, [(RUN, '    if (toks[0].compare(0, 2, "EC") == 0) return toks[1];\n', "")]),
    "no-ec-second-token": (F, [(RUN, '    if (toks[1].compare(0, 2, "EC") == 0) return toks[1];\n', "")]),
    "sentinel-prefix": (F, [(RUN, 'if (name == "WC" || name == "LC" || name == "EC") {',
                             'if (name == "WC" || name == "LC" || name.compare(0, 2, "EC") == 0) {')]),
    "scan-bounded-by-marker": (F, [(RUN, SCAN, SCAN.replace(
        "&& !row;", "&& !row && run.table.rows[r].section == run.table.rows[marker->firstRow].section;"))]),
    "scan-from-file-start": (F, [(RUN, SCAN, SCAN.replace("marker->firstRow", "0"))]),
    "row-match-exact": (F, [(RUN, "return s.size() >= prefix.size() &&", "return s.size() == prefix.size() &&")]),
    "row-match-case-sensitive": (F, [(RUN, "equalsIgnoreCase(std::string_view(s).substr(0, prefix.size()), prefix)",
                                      "std::string_view(s).substr(0, prefix.size()) == prefix")]),
    "marker-no-max": (F, [(RUN, '"#Battle" + std::to_string(std::max(1, run.battleNum))', '"#Battle" + std::to_string(run.battleNum)')]),
    "no-battlenum-increment": (F, [(RUN, "    ++run.battleNum;\n", "")]),
    "history-always-appends": (F, [(RUN, "    if (it != run.history.end())\n        it->column = column;\n    else\n        run.history.push_back({fullName, column});",
                                    "    (void)it;\n    run.history.push_back({fullName, column});")]),
    "grade-3.5-le": (F, [(RUN, "if (2 * sum < 7 * n) return 3;", "if (2 * sum <= 7 * n) return 3;")]),
    "grade-1.5-lt": (F, [(RUN, "if (2 * sum <= 3 * n) return 1;", "if (2 * sum < 3 * n) return 1;")]),
    "no-179-cell": (F, [(CMP, "    applyBtlCorrections(name, out);\n", "")]),
    "179-any-section": (F, [(CMP, "row.section == 9 && ", "")]),
    "179-any-row": (F, [(CMP, 'row.current == "2Vicks5" && ', "")]),
    "driver-advances-on-tier": (F, [(DRIVER, "advanceCampaign(run, b.result.column)", "advanceCampaign(run, b.result.grade.tier)")]),
    "driver-accepts-campaign": (F, [(DRIVER, "    if (ctx.campaign) {", "    if (false) {")]),
    "save-version-ungated": (F, [(SAVE, 'if (save.version >= 6 && hasSection(root, "campaign"))', 'if (hasSection(root, "campaign"))')]),
    "save-column-unchecked": (F, [(SAVE, "r.column >= 1 && r.column <= 5", "r.column >= 0")]),
    "no-resume-at-result": (F, [(RUN, "    run.resumeAtResult = saved.atBattleEnd;\n", "")]),
    "atbattleend-not-read": (F, [(SAVE, '    c.atBattleEnd = readBool(sec, "atbattleend", false);\n', "")]),
    "load-keeps-stale-campaign": (F, [(LOAD, "        ctx.campaign = std::move(campaign);\n",
                                       "        if (campaign) ctx.campaign = std::move(campaign);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s39a.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(filt) + ["--list-tests"], capture_output=True, text=True).stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(filt), capture_output=True, text=True)
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r} (CWG2_DATA?)"
    say(f"baseline {filt}: {n} test cases pass")
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {subprocess.run(['git', '-C', str(root), 'rev-parse', '--short', 'HEAD'], capture_output=True, text=True).stdout.strip()}")
subprocess.run(build, check=True, capture_output=True)
for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
results = {}
try:
    for name in names:
        filt, edits = MUTANTS[name]
        texts = dict(originals)
        for f, old, new in edits:
            assert texts[f].count(old) == 1, (name, f, old)
            texts[f] = texts[f].replace(old, new)
            assert texts[f] != originals[f], (name, "edit changed nothing")
        for f, _, _ in edits: (root / f).write_text(texts[f])
        b = subprocess.run(build, capture_output=True)
        for f, _, _ in edits: (root / f).write_text(originals[f])
        if b.returncode != 0:
            results[name] = "BUILD FAIL"
        else:
            t = subprocess.run(tests(filt), capture_output=True, text=True)
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
