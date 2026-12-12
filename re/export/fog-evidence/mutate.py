"""Run from the repository root after a Ninja build. Mutations never edit a tracked source."""
import concurrent.futures
import json
from pathlib import Path
import shlex
import subprocess
import tempfile

BUILD = Path("build").resolve()
COMMANDS = json.loads((BUILD / "compile_commands.json").read_text())
LINK = shlex.split(subprocess.check_output(
    ["ninja", "-t", "commands", "cwg2_tests"], cwd=BUILD, text=True).splitlines()[-1].split(" && ")[1])
CASES = [
    ("disabled-los", "options_screen.cpp", "lineOfSight_->enabled = !full;", "lineOfSight_->enabled = false;"),
    ("exclusive-range", "spotting.cpp", "<= range", "< range"),
    ("routed-full-range", "spotting.cpp", "range / 2", "range"),
    ("ignore-sight", "spotting.cpp", "!requireLos ||", "(void(requireLos), true) ||"),
    ("no-discovery-stop", "spotting.cpp", "return admitsAt(", "return false && admitsAt("),
    ("ai-has-fog", "spotting.cpp", "state.aiControlled[size_t(state.currentSide)]", "false"),
    ("dot-leak", "battle_hud.cpp", " || !model.state.unitVisible(bu)", ""),
    ("unseen-consent", "battle_screen_attack.cpp", " || !model_.state.units[size_t(target.front())].spotted", ""),
    ("ignore-save", "save_file.cpp", 'readBool(sec, "spotted", true)', 'true'),
]
FILTER = "[spotting],every field toggled*"


def run(case):
    name, file, old, new = case
    entry, = (entry for entry in COMMANDS if Path(entry["file"]).name == file)
    source = Path(entry["file"]).read_text()
    assert source.count(old) == 1, name
    with tempfile.TemporaryDirectory(dir=BUILD) as directory:
        src = Path(directory) / file
        src.write_text(source.replace(old, new))
        obj = str(src.with_suffix(".o"))
        compile_args = shlex.split(entry["command"])
        compile_args[compile_args.index("-o") + 1] = obj
        compile_args[compile_args.index(entry["file"])] = str(src)
        subprocess.run(compile_args, cwd=BUILD, check=True)
        exe = str(src.with_suffix(".test"))
        link = LINK.copy()
        link[link.index("-o") + 1] = exe
        link.insert(link.index("-o"), obj)
        subprocess.run(link, cwd=BUILD, check=True)
        result = subprocess.run([exe, FILTER, "-r", "compact"], cwd=BUILD,
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        failures = [line for line in result.stdout.splitlines() if "FAILED" in line]
        if result.returncode <= 0 or not failures:
            raise RuntimeError(f"{name} did not fail a test\n{result.stdout}")
        return f"{name} detected by {len(failures)} failing assertion(s)"


if __name__ == "__main__":
    subprocess.run([str(BUILD / "cwg2_tests"), FILTER, "-r", "compact"], cwd=BUILD, check=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        for outcome in pool.map(run, CASES):
            print(outcome)
