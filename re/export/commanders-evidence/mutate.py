"""Run from a built Ninja tree with compile_commands.json. No source or archive edits."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[3]
build = root / "build"
commands = {Path(c["file"]).name: shlex.split(c["command"])
            for c in json.loads((build / "compile_commands.json").read_text())}
link = subprocess.check_output(["ninja", "-t", "commands", "cwg2_tests"], cwd=build, text=True)
link = shlex.split(link.splitlines()[-1].split(" && ")[1])
mutations = [
    ("org_chart.cpp", "d <= 3 ? 1", "d < 3 ? 1"),
    ("org_chart.cpp", "d <= 8 ? 2", "d < 8 ? 2"),
    ("org_chart.cpp", "u.mp != unitFullMp(u, unitTypes)", "false"),
    ("org_chart.cpp", "!inCommanderGroup(s, to, org)", "false"),
    ("org_chart.cpp", "to.arrivalTurn != placementGate", "false"),
    ("combat.cpp", "unit.hqBand == 1 ? 2 : 4", "unit.hqBand == 1 ? 4 : 2"),
    ("combat.cpp", "hq->formation == 1", "hq->formation == 0"),
    ("combat.cpp", "unit.commanderNear && !attached", "unit.commanderNear"),
    ("battle_screen.cpp", "commanderHoldMs_ = 500;", "commanderHoldMs_ = 0;"),
    ("battle_screen.cpp", "if (e.rightButton) {  // 00417010", "if (false) {"),
]


def run(mutation):
    name, old, new = mutation
    cmd = commands[name].copy()
    source = Path(cmd[-1]).read_text()
    assert source.count(old) == 1, old
    with TemporaryDirectory(dir=build) as tmp:
        directory = Path(tmp)
        (directory / name).write_text(source.replace(old, new))
        cmd[-1] = str(directory / name)
        obj = str(directory / "mutant.o")
        cmd[cmd.index("-o") + 1] = obj
        cmd = [{"-O2": "-O0", "-g": "-g0"}.get(arg, arg) for arg in cmd]
        subprocess.run(cmd, cwd=build, check=True)
        # Define the mutated symbols first so ld does not extract that archive member.
        ld = link.copy()
        ld.insert(1, obj)
        exe = str(directory / "test")
        ld[ld.index("-o") + 1] = exe
        subprocess.run(ld, cwd=build, check=True)
        result = subprocess.run([exe, "[commanders]", "--reporter", "compact"],
                                cwd=build, capture_output=True, text=True)
        assert result.returncode > 0 and "failed" in result.stdout.lower(), (mutation, result)
        return f"KILLED {name}  {old} -> {new}"


with ThreadPoolExecutor(max_workers=3) as pool:
    for line in pool.map(run, mutations):
        print(line, flush=True)
