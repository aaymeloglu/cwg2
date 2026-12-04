"""Mutation check for Stage 40 lane A: the reload's org merge (004ad770, its update arm's refresh set, the append
arm's take, DEVIATION #192), regeneration (004acd40: the n == 1 copy and the draw order) and the org->unit copy.
Each mutant must fail a [stage40][army] test that is not [stage40-merge] (those SKIP until lane B's tier entry
merges). The KernH -> McDl1 corpus case is in the filter, so CWG2_DATA must point at the game data.
Usage: mutate_s40a.py <worktree root> [mutant-name ...]   (no names: every mutant)
Results append to mutate_s40a.log. The harness is mutate_s39a.py's."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
ARMY = "engine/src/rules/campaign_army.cpp"
F = "[stage40][army]~[stage40-merge]"
FM = "[stage40][army]"  # the merged branch: the fill tests run
CLEAR = "clearLeader(L, poolHit ? hit.holder : hit.r);"
F6F7 = ("            r.f6 = draw(b.f6, i, kStatSpread[s], s6);\n            s6 += r.f6;\n"
        "            r.f7 = draw(b.f7, i, kStatSpread[s], s7);\n            s7 += r.f7;\n")
F7F6 = ("            r.f7 = draw(b.f7, i, kStatSpread[s], s7);\n            s7 += r.f7;\n"
        "            r.f6 = draw(b.f6, i, kStatSpread[s], s6);\n            s6 += r.f6;\n")
MUTANTS = {
    # The update arm's refresh set (pins-reload §2.1).
    "update-keeps-f21": (F, [(ARMY, "            o.f21 = n.f21;\n", "")]),
    "update-keeps-f17": (F, [(ARMY, "            o.brigadeOrgId = n.brigadeOrgId;\n", "")]),
    "update-refreshes-f9": (F, [(ARMY, "            o.f21 = n.f21;\n", "            o.f21 = n.f21;\n            o.f9 = n.f9;\n")]),
    "update-weapon-player-side": (F, [(ARMY, "if (o.side != playerSide) o.weaponId", "if (o.side == playerSide) o.weaponId")]),
    # The append arm's take (§2.2).
    "append-no-take": (F, [(ARMY, CLEAR, "clearLeader(L, poolHit ? hit.holder : kNoneId);")]),
    "append-keeps-like-update": (F, [(ARMY, "if (!appending && hit.r != kNoneId && hit.flag)", "if (hit.r != kNoneId && hit.flag)")]),
    "append-scans-itself": (F, [(ARMY, "findNaming(L, appending ? i : int(army_.orgs.size()))", "findNaming(L, int(army_.orgs.size()))")]),
    # DEVIATION (#192).
    "192-clears-org-1": (F, [(ARMY, CLEAR, "clearLeader(L, hit.r);")]),
    "192-no-clear": (F, [(ARMY, CLEAR, "clearLeader(L, poolHit ? kNoneId : hit.r);")]),
    "192-self-by-holder": (F, [(ARMY, "        if (hit.r == i) {", "        if ((hit.flag ? hit.r : hit.holder) == i) {")]),
    # The append arm's 4ada8c self case (a one-org army), and the copy's unresolved unit (org 0).
    "append-self-installs": (F, [(ARMY, "        if (hit.r == i) {", "        if (!appending && hit.r == i) {")]),
    "unit-org-unresolved-skipped": (F, [(ARMY, "            if (army.orgs.empty()) continue;\n", "            continue;\n")]),
    # The fill (004ad4d0 / 004ad510), live once lanes B and C merged.
    "fill-no-u18-restore": (FM, [(ARMY, "if (unresolvedU18[i] != kNoneId) army.orgs[i].u18", "if (false) army.orgs[i].u18")]),
    "fill-unresolved-commander-vacant": (FM, [(ARMY, " && !unresolvedCommander[i]) fillOrgCommand", ") fillOrgCommand")]),
    # Regeneration's n == 1 copy (§5 item 4).
    "n1-no-f8": (F, [(ARMY, "            r.f8 = 99;\n", "")]),
    "n1-draws": (F, [(ARMY, "        if (n == 1) {", "        if (n == -1) {")]),
    "n1-no-type-weapon": (F, [(ARMY, "            r.unitTypeId = b.unitTypeId;\n            r.weaponId = b.weaponId;\n", "")]),
    "n1-no-weapon-row": (F, [(ARMY, "            orgWeapons[size_t(regiments[0])] = bWeapon;\n", "")]),
    # Regeneration's draw order and moduli (§5 item 5, §12 item 3).
    "draw-f7-before-f6": (F, [(ARMY, F6F7, F7F6)]),
    "draw-last-men": (F, [(ARMY, "r.men = (n - i == 1) ? b.men - sMen :", "r.men = false ? b.men - sMen :")]),
    "draw-weapon-signed": (F, [(ARMY, "draw(std::max(bWeapon, 0), i, kWeaponSpread[s], 0)", "draw(std::max(bWeapon, 0), i, kWeaponSpread[s], s6)")]),
    "draw-sign-strict": (F, [(ARMY, "roundHalfAway(double(sum) / i) <= base ? 1 : -1", "roundHalfAway(double(sum) / i) < base ? 1 : -1")]),
    "draw-signed-modulus": (F, [(ARMY, "return base + sign * rng.roll(0, spread - 1);", "return base + sign * rng.roll(0, spread);")]),
    "draw-sums-post-clamp": (F, [(ARMY, "            s6 += r.f6;\n            r.f7 =", "            r.f7 ="),
                                 (ARMY, "*v = std::clamp(*v, 1, 99);\n", "*v = std::clamp(*v, 1, 99);\n            s6 += r.f6;\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s40a.log"), "a")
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
