"""Mutation check for Stage 38 lane A: the Civilwar.ini VP constants (0045ab90), the .SCF VP= seed, the live
per-hex VP state and its save/restore, 00475280, the melee VP add 0045a7b0 (#60, DEVIATION #170) and the live
list8 readers (AI ratio, AI scorers, map flag). Each mutant must fail a [stage38] test.
Usage: mutate_s38.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or a corpus case skips (the baseline refuses a skip).
Results append to mutate_s38.log."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
RULES = "engine/src/gamedata/vp_rules.cpp"
STATE = "engine/src/rules/battle_state.cpp"
BASICS = "engine/src/rules/combat_basics.h"
SAVE = "engine/src/shell/save_file.cpp"
RESTORE = "engine/src/shell/battle_restore.cpp"
MELEE = "engine/src/rules/melee_resolution.cpp"
AI = "engine/src/rules/ai_planner.cpp"
RENDER = "engine/src/battle/map_renderer.cpp"

SEED = "        st.vpAccrued[side] = st.vpHexValue[side] = set.info.vp[side];\n"
OVERRIDE = "    if (const auto it = vpPairs.find(hexId); it != vpPairs.end()) return it->second;\n"
COUNT_OVERRIDE = "    if (const auto it = meleeVpCounts.find(hexId); it != meleeVpCounts.end()) return it->second;\n"
CALL = "    addMeleeAttackVp(state, in.tables.map, ctx.targetHex);\n"
STRIP = "    if (result.captured) stripAbatisAt(state, in.tables.map, in.tables.tileInfo, ctx.targetHex);\n"
LEVEL = "    const bool regiment = state.scenarioLevel == 3;"
SUPPLY = "    if (!hex || supplyFlagSum(*hex) != 0) return;  // 45a7e8..45a7f5"
SUM = "    if (pair[0] + pair[1] > 0) {  // 45a7fb..45a80b"
CAP = "        for (int& v : pair) v = std::min(v + add, kMeleeVpCap);"
EXACT = "    if (count != rules.attacksToCreate) return;  // 45a869: exact match only"
RATIO_A = "                if (owner == a) sumA += state.vpValueAt(*map, hexId, a);"
VPAT = "    return mapCtx.map ? state.vpValueAt(*mapCtx.map, hexId, side) : 0;"
FLAG = "                const std::array<int, 2> vp = model.state.vpPairAt(map, hexId);"

F = "[stage38]"
MUTANTS = {
    # A1
    "no-seed": (F, [(STATE, SEED, "        ;\n")]),
    "creation-not-halved": (F, [(RULES, 'atoiKey("VP_creation_regiment") / 2;', 'atoiKey("VP_creation_regiment");')]),
    "hold-not-halved": (F, [(RULES, "nullptr) * 0.5);", "nullptr));")]),
    "pair-ignores-override": (F, [(STATE, OVERRIDE, "")]),
    "count-ignores-override": (F, [(STATE, COUNT_OVERRIDE, "")]),
    "ceil-no-slack": (F, [(BASICS, "constexpr double kSlack = 0.999999999;", "constexpr double kSlack = 1.0;")]),
    "save-drops-hexvp": (F, [(SAVE, 'csvSplitStrings(vpSec.optValue("hexvp", ""))', "csvSplitStrings(std::string())")]),
    "save-drops-pts-from-vps": (F, [(SAVE, 'readPairInto(vpSec, "pts_from_VPs", save.state.vpFromHexes);\n', "")]),
    "restore-keeps-saved-rules": (F, [(RESTORE, "    state.vpRules = authored.vpRules;", "   ")]),
    # A2
    "melee-no-call": (F, [(MELEE, CALL, "")]),
    "melee-only-on-capture": (F, [(MELEE, CALL, ""),
                                  (MELEE, STRIP, STRIP.replace(
                                      "ctx.targetHex);\n",
                                      "ctx.targetHex), addMeleeAttackVp(state, in.tables.map, ctx.targetHex);\n"))]),
    "melee-level-inverted": (F, [(MELEE, LEVEL, LEVEL.replace("== 3", "!= 3"))]),
    "melee-no-supply-skip": (F, [(MELEE, SUPPLY, "    if (!hex) return;")]),
    "melee-sum-ge": (F, [(MELEE, SUM, SUM.replace("> 0", ">= 0"))]),
    "melee-no-cap": (F, [(MELEE, CAP, "        for (int& v : pair) v = v + add;")]),
    "melee-original-slot1-cap": (F, [(MELEE, CAP,
                                      "        pair[0] = std::min(pair[0] + add, kMeleeVpCap);\n"
                                      "        pair[1] += add;\n        if (pair[1] > kMeleeVpCap) pair[0] = kMeleeVpCap;")]),
    "creation-at-or-after": (F, [(MELEE, EXACT, EXACT.replace("count != ", "count < "))]),
    # A3
    "ratio-reads-map": (F, [(AI, RATIO_A, "                if (owner == a) sumA += vpValueOf(*hex, a);")]),
    "vpat-reads-map": (F, [(AI, VPAT, "    const MapHex* hex = mapCtx.map ? hexAt(*mapCtx.map, hexId) : nullptr;\n"
                                      "    return hex ? vpValueOf(*hex, side) : 0;")]),
    "flag-reads-map": (F, [(RENDER, FLAG, "                const std::array<int, 2> vp = hex ? std::array<int, 2>{"
                                          "vpValueOf(*hex, 0), vpValueOf(*hex, 1)} : std::array<int, 2>{};")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s38.log"), "a")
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
