"""Mutation check for Stage 39 lane C: campaign routing, the select and choice screens, the campaign end.
Each mutant must fail a [stage39-c] test.
Usage: mutate_s39_c.py <worktree root> [--lane-a REF] [mutant-name ...]   (no names: every mutant)
Results append to mutate_s39_c.log. Run with CWG2_DATA set: the corpus cases must not skip.
--lane-a REF overlays lane A's campaign_run.cpp and campaign.cpp from REF for the run (restored after),
so the [campaign-merge] cases in [stage39-c] run instead of skipping. Without it those cases skip and
the baseline refuses to run."""
import datetime, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
args = sys.argv[2:]
laneA = None
if "--lane-a" in args:
    i = args.index("--lane-a")
    laneA = args[i + 1]
    del args[i:i + 2]
only = args
OVERLAY = ["engine/src/rules/campaign_run.cpp", "engine/src/gamedata/campaign.cpp"]
FLOW = "engine/src/shell/campaign_flow.cpp"
SELECT = "engine/src/shell/screens/campaign_select_screen.cpp"
COMMON = "engine/src/shell/screens/select_common.h"
END = "engine/src/shell/screens/campaign_end_screen.cpp"
MENU = "engine/src/shell/screens/main_menu_screen.cpp"

SEAT = "        model->state.aiControlled[static_cast<size_t>(1 - side)] = true;\n"
PLAYER = "        model->playerSide = side;\n"
BEGIN = "        ctx.campaign = startCampaign(std::move(files.info), std::move(files.table), side);\n"
STAGE_NOTE = "    // currentStem is the run's (startCampaign, advanceCampaign, commitBattleChoice), not set here.\n"
COMMIT = "    commitBattleChoice(*ctx.campaign, stem);\n"
ABANDON = "    ctx.campaign.reset();\n    if (!ctx.screens) return;\n"
SORT = "    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {"
PICK = "        commitCampaignChoice(ctx, choiceStems_[static_cast<size_t>(sel)]);\n"
REFUSE_683 = "        ctx.screens->showNotice(ctx, kStartRefusal);\n"
REFUSE_669 = "            ctx.screens->showNotice(ctx, kChoiceRefusal);\n"
ESCAPE = "            if (!choice_) ctx.screens->requestPhase(GamePhase::MainMenu);\n"
CHOICE_ONLY_START = "    if (choice_) {\n        if (kWell.contains(x, y)) list_.handleEvent(UiEvent::mouseDown(x, y));\n        return;\n    }\n"
FIXED_SIDE = "        side_ = ctx.campaign->side == 0 ? ArmySide::Confederate : ArmySide::Union;\n"
ORIGIN = "constexpr int kPaintingOriginX = 241;"
FLAG = "inline constexpr Rect kFlagSlotConfederate{70, 22, 82, 64};"
END_EXIT = "    // The campaign is over whichever way the screen is left.\n    ctx.campaign.reset();\n"
QUIRK = "e.x < r.y + r.h) return;"
MENU_CLEAR = "    ctx.campaign.reset();\n    // Resolve the style"
UP_ARROW = "    if (kUpArrow.contains(e.x, e.y) && canScrollUp()) {"
SCROLL_DOWN = "    if (kDownArrow.contains(e.x, e.y) && canScrollDown()) {"

F = "[stage39-c]"
MUTANTS = {
    # side -> seat
    "seat-ai-on-player": (F, [(FLOW, SEAT, SEAT.replace("1 - side", "side"))]),
    "seat-player-always-0": (F, [(FLOW, PLAYER, "        model->playerSide = 0;\n")]),
    # not found / failed stage ends the campaign
    "abandon-keeps-campaign": (F, [(FLOW, ABANDON, "    if (!ctx.screens) return;\n")]),
    # the choice commit stages the picked stem
    "choice-unsorted": (F, [(SELECT, SORT, "    if (false) std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {")]),
    "choice-picks-token-order": (F, [(SELECT, PICK, "        commitCampaignChoice(ctx, ctx.campaign->pendingChoices[static_cast<size_t>(sel)]);\n")]),
    "choice-no-commit": (F, [(FLOW, COMMIT, "")]),
    # #180: a new campaign replaces the old run; staging leaves currentStem to the run
    "begin-keeps-stale-run": (F, [(FLOW, BEGIN, "        { CampaignRun fresh = startCampaign(std::move(files.info), std::move(files.table), side);\n"
                                                "          if (ctx.campaign) { fresh.history = ctx.campaign->history; fresh.killed = ctx.campaign->killed; }\n"
                                                "          ctx.campaign = std::move(fresh); }\n")]),
    "stage-writes-current-stem": (F, [(FLOW, STAGE_NOTE, "    ctx.campaign->currentStem = stem;\n")]),
    "choice-no-669": (F, [(SELECT, REFUSE_669, "")]),
    "choice-escape-backs-out": (F, [(SELECT, ESCAPE, "            ctx.screens->requestPhase(GamePhase::MainMenu);\n")]),
    "choice-has-back-plate": (F, [(SELECT, CHOICE_ONLY_START, "")]),
    "choice-side-not-fixed": (F, [(SELECT, FIXED_SIDE, "")]),
    # D6 refusal, D1 flag slot, D2 painting origin
    "start-no-683": (F, [(SELECT, REFUSE_683, "")]),
    "flag-at-atlas-home": (F, [(COMMON, FLAG, FLAG.replace("{70, 22,", "{28, 23,"))]),
    "painting-old-origin": (F, [(SELECT, ORIGIN, ORIGIN.replace("241", "254"))]),
    # the campaign is cleared at the end and on the main menu
    "end-keeps-campaign": (F, [(END, END_EXIT, "")]),
    "menu-keeps-campaign": (F, [(MENU, MENU_CLEAR, "    // Resolve the style")]),
    # the end screen's exit quirk and scroll bound
    "end-quirk-fixed": (F, [(END, QUIRK, "e.y < r.y + r.h) return;")]),
    "end-scroll-unbounded": (F, [(END, SCROLL_DOWN, "    if (kDownArrow.contains(e.x, e.y)) {")]),
    "end-disabled-arrow-swallows": (F, [(END, UP_ARROW, UP_ARROW.replace(" && canScrollUp()) {", ") {\n        if (canScrollUp())"))]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
overlaid = {}
if laneA:
    for f in OVERLAY:
        shown = git("show", f"{laneA}:{f}")
        assert shown.returncode == 0, shown.stderr
        overlaid[f] = (root / f).read_text()
        (root / f).write_text(shown.stdout)
log = open(pathlib.Path(__file__).with_name("mutate_s39_c.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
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
    over = f" with lane A overlay {laneA} @ {git('rev-parse', '--short', laneA).stdout.strip()}" if laneA else ""
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}{over}")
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
    for f, text in overlaid.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
