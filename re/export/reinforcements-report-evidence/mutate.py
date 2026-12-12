"""Run from a built Ninja tree's project root with SDKROOT exported.
Compile each altered source outside the checkout and link its object in
front of the unmodified archives. The working tree stays unchanged.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import pathlib
import shlex
import subprocess
import tempfile

build = pathlib.Path("build").resolve()
commands = json.loads((build / "compile_commands.json").read_text())
ninja = subprocess.check_output(["ninja", "-C", build, "-t", "commands", "cwg2_tests"], text=True)
link = shlex.split(ninja.splitlines()[-1].split(" && ")[1])
out = link.index("-o")
source = "shell/screens/reinforcements_report.cpp"
screen = "shell/screens/battle_screen.cpp"
tent = "shell/screens/command_tent_screen.cpp"
hud = "shell/screens/battle_hud.cpp"
cases = [
    ("line-gap", source, "80 + (i + 1)", "80 + (2 * i + 1)"),
    ("overflow", source, "std::min(pageSize, available)", "available"),
    ("arrows", source, "rows > pageSize", "rows >= pageSize"),
    ("next-page", source, "first_ += pageSize", "first_ += pageSize - 1"),
    ("time-reset", source, "first_ = 0;", ""),
    ("accelerator", screen, "dispatchMenuCommand(ctx, menu_cmd::kReinforcementsReport);", ""),
    ("ai-guard", screen, "if (!panelClicksRefused()) openReinforcements", "if (true) openReinforcements"),
    ("tent-mask", tent, "mask_.width + x)] == 3", "mask_.width + x)] == 1"),
    ("return", screen, "openReinforcements(ctx, OverlayTransition::kOpenTent)", "openReinforcements(ctx, OverlayTransition::kClose)"),
    ("side", source, "u.side != state.currentSide || !u.arrivalTurn", "u.side == state.currentSide || !u.arrivalTurn"),
    ("turn", source, "u.arrivalTurn != selected", "u.arrivalTurn > selected"),
    ("order", source, "sortRows(rows_);", ""),
    ("strength", source, "u.origMen, u.hexId", "u.men, u.hexId"),
    ("flash", source, "flash_.defer(e);", ""),
    ("arrival-dot", hud, "u.arrivalTurn != *arrivalTurn", "u.arrivalTurn == *arrivalTurn"),
    ("fit", source, "{394, 192, 244, 247}", "{394, 192, 244, 300}"),
]

def run(exe):
    return subprocess.run([exe, "[reinforcements-report]", "-r", "compact"], cwd=build, capture_output=True, text=True, errors="replace")

def check(case):
    label, name, old, new = case
    path = pathlib.Path("engine/src", name).resolve()
    cmd = shlex.split(next(x["command"] for x in commands if x["file"] == str(path)))
    text = path.read_text()
    assert text.count(old) == 1, label
    with tempfile.TemporaryDirectory() as scratch:
        mutant = pathlib.Path(scratch) / path.name
        mutant.write_text(text.replace(old, new))
        obj = str(mutant.with_suffix(".o"))
        exe = str(mutant.with_suffix(""))
        cmd[cmd.index(str(path))] = str(mutant)
        cmd[cmd.index("-o") + 1] = obj
        subprocess.run(cmd, cwd=build, check=True)
        subprocess.run(link[:out] + [obj, "-o", exe] + link[out+2:], cwd=build, check=True)
        t = run(exe)
        assert t.returncode > 0 and "failed" in t.stdout.lower(), (label, t.returncode, t.stdout, t.stderr)
        return label + " killed"

clean = run(build / "cwg2_tests")
assert clean.returncode == 0 and "skipped" not in clean.stdout and "passed" in clean.stdout
print(clean.stdout.strip())
with ThreadPoolExecutor(3) as pool:
    for status in pool.map(check, cases):
        print(status)
