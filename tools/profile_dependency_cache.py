"""Portable synthetic compiler benchmark; not a ShaderWall Windows timing."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from verify_dependencies import DependencyCache, trace_paths


def benchmark(clang, units=16, jobs=4):
    with tempfile.TemporaryDirectory(prefix='sw-cache-benchmark-') as folder:
        base = Path(folder)
        root = base / 'source'
        root.mkdir()
        shared = root / 'shared.h'
        shared.write_text('#pragma once\n' + ''.join(f'inline int f{i}(int x) {{ return x + {i}; }}\n' for i in range(3500)))
        leaf = root / 'leaf.h'
        leaf.write_text('#define VALUE 1\n')
        shader = root / 'shader.hlsl'
        shader.write_text('shader before')
        sources = []
        for i in range(units):
            p = root / f'tu{i}.cpp'
            p.write_text('#include "shared.h"\n' + ('#include "leaf.h"\nint t = VALUE;\n' if i == 0 else 'int t = f123(4);\n'))
            sources.append(p)
        rows = []
        def run(label, enabled=True, fail=False):
            start = time.perf_counter()
            cache = DependencyCache(root, base / 'cache.json', tools=[clang], environment={}, include_roots=[], enabled=enabled)
            def check(unit):
                args = [clang, '/Zs', '/showIncludes', str(unit)]
                hit = cache.lookup(unit, args)
                if hit is not None:
                    return False, hit['exit']
                proc = subprocess.run(args, cwd=root, capture_output=True, text=True)
                cache.remember(unit, args, trace_paths(proc.stdout + proc.stderr, 'msvc', root), {'exit':proc.returncode, 'errors':int(proc.returncode != 0)})
                return True, proc.returncode
            with ThreadPoolExecutor(max_workers=jobs) as pool:
                outcomes = list(pool.map(check, sources))
            cache.save()
            row = {'scenario': label, 'seconds': round(time.perf_counter()-start, 4), 'compiler_invocations':sum(a for a,b in outcomes), 'failed_units':sum(b != 0 for a,b in outcomes)}
            if bool(row['failed_units']) != fail:
                raise RuntimeError(f'Unexpected result: {row}')
            rows.append(row)
        run('baseline-every-unit', False)
        run('cold-cache')
        run('warm-unchanged')
        shader.write_text('shader after')
        run('shader-only-edit')
        leaf.write_text('#define VALUE 2\n')
        run('leaf-header-edit')
        shared.write_text(shared.read_text()+'\n// shared edit\n')
        run('shared-header-edit')
        leaf.write_text('#define VALUE !!\n')
        run('intentional-failure', fail=True)
        run('repeated-failure', fail=True)
        return {'compiler':clang,'version':subprocess.check_output([clang,'--version'],text=True).splitlines()[0], 'units':units,'jobs':jobs,'shared_functions':3500,'results':rows}

if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--compiler',default=shutil.which('clang-cl'))
    p.add_argument('--units',type=int,default=16)
    p.add_argument('--jobs',type=int,default=4)
    a=p.parse_args()
    if not a.compiler or a.units<2 or a.jobs<1:p.error('clang-cl and positive units/jobs required')
    print(json.dumps(benchmark(a.compiler,a.units,a.jobs),indent=2))
