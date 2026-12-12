"""Run from a configured, built checkout. Compile and link private mutant objects in parallel."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import json, shlex, subprocess as sp, tempfile
build = Path('build').resolve()
commands = json.loads((build/'compile_commands.json').read_text())
link = shlex.split(sp.check_output(['ninja','-t','commands','cwg2_tests'],cwd=build,text=True).splitlines()[-1].split(' && ')[1])
def check(case):
    name, file, before, after, tag = case
    entry = next(x for x in commands if x['file'].endswith('/'+file))
    src = Path(entry['file']).read_text()
    assert src.count(before)==1, name
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        cpp, obj, exe = (Path(tmp)/x for x in ('mutant.cpp','mutant.o','tests'))
        cpp.write_text(src.replace(before,after))
        compile = shlex.split(entry['command'])
        compile[compile.index('-o')+1] = str(obj)
        compile[compile.index(entry['file'])] = str(cpp)
        sp.run(compile,cwd=build,check=True)
        args = link.copy()
        args[args.index('-o')+1] = str(exe)
        args.insert(args.index('-o'),str(obj))
        sp.run(args,cwd=build,check=True)
        result = sp.run([exe,tag],cwd=build,capture_output=True,text=True)
        assert result.returncode > 0 and 'failed' in result.stdout.lower(),(name,result.stdout[-400:])
        return name+' rejected'
cases = [
    ('scroll-clears-move', 'options_screen.cpp', 'work_.moveSpeed = moveSpeed_->value();', 'work_.moveSpeed = work_.scrollSpeed ? 0 : moveSpeed_->value();', '[battle-options]'),
    ('move-overwrites-scroll', 'options_screen.cpp', 'work_.scrollSpeed = scrollSpeed_->value();', 'work_.scrollSpeed = moveSpeed_->value();', '[battle-options]'),
    ('accelerator', 'battle_screen.cpp', "dispatchMenuCommand(ctx, menu_cmd::kOptions);", "return;", '[battle-options]'),
    ('setup-lock', 'options_screen.cpp', 'static_cast<int>(work_.difficulty), !battle_', 'static_cast<int>(work_.difficulty), true', '[battle-options]'),
    ('disable-sfx', 'options_screen.cpp', 'ctx.sfx->setEnabled(enabled);', 'ctx.sfx->setEnabled(true);', '[battle-options]'),
    ('table', 'battle_screen.cpp', 'report == CombatReport::OnlyDefend && aiControlsCurrentSide()', 'report == CombatReport::OnlyDefend && !aiControlsCurrentSide()', '[battle-options]'),
    ('delay', 'battle_screen_input.cpp', 'points * prefs_->moveSpeed', 'points * 0', '[battle-options]'),
    ('endpoint', 'options_screen.cpp', 'value >= 100', 'value > 100', '[battle-options]'),
    ('scroll', 'battle_screen.cpp', 'if (e.isRepeat && scrollDelay_ > 0) return;', '', '[battle-options]'),
    ('overlay', 'battle_screen.cpp', 'if (overlay_) {\n        overlay_->handleEvent(ctx, e);', 'if (false) {\n        overlay_->handleEvent(ctx, e);', '[battle-options]'),
]
with ThreadPoolExecutor(4) as pool:
    for result in pool.map(check,cases): print(result)
