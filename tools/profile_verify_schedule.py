#!/usr/bin/env python3
"""Measure scheduler overhead/speedup on real, independent clang-cl syntax jobs.

Synthetic portable workload, not a ShaderWall Windows or shader benchmark.
All runs execute all translation units; no result or compilation cache.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import statistics
import subprocess
import time
from verify_schedule import Job, run_jobs
from verify_workspace import atomic_json


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out',type=Path,required=True)
    p.add_argument('--jobs',type=int,default=4)
    p.add_argument('--units',type=int,default=16)
    p.add_argument('--functions',type=int,default=7000)
    p.add_argument('--repeat',type=int,default=3)
    a=p.parse_args()
    if min(a.jobs,a.units,a.functions,a.repeat)<1:p.error('positive sizes required')
    clang=shutil.which('clang-cl')
    if not clang:p.error('clang-cl unavailable')
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
    source=out/'source';source.mkdir()
    (source/'common.h').write_text(''.join(f'inline int f{i}(int x){{return x+{i};}}\n' for i in range(a.functions)))
    files=[]
    for i in range(a.units):
        file=source/f'u{i}.cpp';file.write_text(f'#include "common.h"\nint unit{i}(){{return f{i%a.functions}({i});}}\n');files.append(file)
    jobs=[Job(file.stem,(clang,'/nologo','/Zs',str(file)),True,120) for file in files]
    rows=[]
    for repeat in range(a.repeat):
        for label,count in ([('serial',1),('pool',a.jobs)] if repeat%2==0 else [('pool',a.jobs),('serial',1)]):
            log=out/f'{label}-{repeat+1}';log.mkdir()
            env=dict(os.environ,SHADERWALL_JOBS=str(count))
            start=time.perf_counter();result=run_jobs(jobs,source,env,log);seconds=time.perf_counter()-start
            rows.append({'label':label,'repeat':repeat+1,'requested_workers':count,'seconds':seconds,'processes':len(result),'failed':sum(x['exit']!=0 for x in result)})
            atomic_json(log/'jobs.json',result)
            if rows[-1]['failed']:raise RuntimeError(f'Compile failed; see {log}')
    medians={label:statistics.median(row['seconds'] for row in rows if row['label']==label) for label in ('serial','pool')}
    result={'workload':'synthetic real clang-cl /Zs','compiler':clang,'compiler_version':subprocess.check_output([clang,'--version'],text=True).splitlines()[0],
            'compiler_sha256':hashlib.sha256(Path(clang).read_bytes()).hexdigest(),'units':a.units,'header_functions':a.functions,'runs':rows,'medians_seconds':medians,
            'speedup':medians['serial']/medians['pool']}
    atomic_json(out/'schedule-profile.json',result)
    print(json.dumps(result,indent=2))


if __name__=='__main__':main()
