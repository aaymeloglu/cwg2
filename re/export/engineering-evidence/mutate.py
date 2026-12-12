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
    ('works-order','orders.cpp','if (unitClassOf(unit, unitTypes) == 2) {\n        if (!engineerWorkAt', 'if (false) {\n        if (!engineerWorkAt','[stage54]'),
    ('ruin','abatis_strip.cpp','code[0] = connected * 2;', 'code[0] = connected;', '[engineering]'),
    ('reverse-link','abatis_strip.cpp','pattern[(d + 3) % 6 + 1] = connected;', 'pattern[(d + 3) % 6 + 1] = 0;', '[engineering]'),
    ('transfx','abatis_strip.cpp','if (!trans.find(unsigned(hex->u2) | kAbatisTerrFxBit)) return false;', '', '[engineering]'),
    ('restore','abatis_strip.cpp','if (!patch.prepare(map, tileInfo, id)) return false;', 'if (!patch.prepare(map, tileInfo, id)) return true;', '[engineering]'),
    ('save','save_file.cpp','writeHexes("abatisbuilt", save.state.abatisBuiltHexes);', '', '[engineering]'),
]
with ThreadPoolExecutor(4) as pool:
    for result in pool.map(check,cases): print(result)
