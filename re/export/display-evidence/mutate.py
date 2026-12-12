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
    ("spotting.cpp", "for (BattleUnit& u : state.rosterRecords())", "for (BattleUnit& u : state.units)"),
    ("battle_restore.cpp", "u.spotted = initiallySpotted(state, u)", "u.spotted = true"),
    ("battle_hud.cpp", "e.x - content.x - 11", "e.x - content.x"),
    ("battle_screen.cpp", "model_.display.grayout && model_.state.currentSide", "model_.state.currentSide"),
    ("battle_screen.cpp", "display.highlight == choice", "false"),
    ("battle_screen.cpp", "if (!e.isRepeat && !e.shift)\n            dispatchMenuCommand(ctx, menu_cmd::kHighlights", "if (!e.shift)\n            dispatchMenuCommand(ctx, menu_cmd::kHighlights"),
    ("battle_hud.cpp", "u.supply <= full / 2", "u.supply < full / 2"),
    ("battle_hud.cpp", "u.side == state.viewerSide() && u.mp > 0", "u.mp > 0"),
    ("battle_hud.cpp", "if (choice == Highlight::Reinforcements) return u.arrivalTurn != 0", "if (choice == Highlight::Reinforcements) return false"),
    ("battle_hud.cpp", "if (!hex || supplyFlagSum(*hex) > 0)", "if (!hex)"),
    ("battle_hud.cpp", "if (state.removedFromRoster(u) || !state.unitVisible(u)) continue;\n            if (highlightUnit", "if (state.removedFromRoster(u)) continue;\n            if (highlightUnit"),
    ("map_renderer.cpp", "model.display.defended && bu.defensesThisTurn > 0", "bu.defensesThisTurn > 0"),
    ("map_renderer.cpp", "std::min(3, bu.defensesThisTurn)", "std::min(2, bu.defensesThisTurn)"),
    ("map_renderer.cpp", "if (model.display.grid)", "if (false)"),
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
        result = subprocess.run([exe, "[display],[spotting]", "--reporter", "compact"],
                                cwd=build, capture_output=True, text=True)
        assert result.returncode > 0 and "failed" in result.stdout.lower(), (mutation, result)
        return f"KILLED {name}  {old!r} -> {new!r}"


with ThreadPoolExecutor(max_workers=3) as pool:
    for line in pool.map(run, mutations):
        print(line, flush=True)
