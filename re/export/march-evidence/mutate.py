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
    ('approach','combat.cpp','if (opts.beforeApproach) {','if (false) {','[march]'),
    ('river','movement_cost.cpp','mask &= ~(0x20u | 0x40u);','mask &= ~0x20u;','[march]'),
    ('flight','movement_flow.cpp','if (attack) applyMarchFatigue','if (false) applyMarchFatigue','[march]'),
    ('beginner','movement_cost.cpp','rolls.difficulty == 0 || ','','[march]'),
    ('equality','movement_cost.cpp','draw * divisor <=','draw * divisor <','[march]'),
    ('autoplay','movement_cost.cpp','ai ? autoPlay','false ? autoPlay','[march]'),
    ('phase','movement_cost.cpp','== 4 ? 2','== 4 ? 0','[march]'),
    ('move','movement_flow.cpp','applyMarchFatigue(state, unitIdx, from, stepHex, tables, rolls);','','[march]'),
]
with ThreadPoolExecutor(4) as pool:
    for result in pool.map(check,cases): print(result)
