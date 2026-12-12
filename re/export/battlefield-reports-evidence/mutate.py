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
source = "battle/map_report_paint.cpp"
screen = "shell/screens/battle_screen.cpp"
cases = [
    ("labels", screen, "reports_.active(MapReport::Labels) ?", "false ?"),
    ("tick", screen, "reports_.toggle(static_cast<MapReport>(i));", ""),
    ("front", source, "stack.front()", "stack.back()"),
    ("visibility", source, "&& unitVisible(first)", ""),
    ("terrain-selection", source, "unit ? *unit :", "false ? *unit :"),
    ("clip-bottom", source, "top + 365", "top + 366"),
    ("morale", source, "value = unit->stat9", "value = unit->mp"),
    ("vp-pair", source, "if (vp[1])", "if (!vp[1])"),
    ("fp-scale", source, "difficulty) * 0.01", "difficulty) * 0.05"),
]

def run(exe):
    return subprocess.run([exe, "[map-reports]", "-r", "compact"], cwd=build, capture_output=True, text=True)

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
