#!/usr/bin/env python3
"""Read retained gate reports; account for CPU waves once, not per worker.

No automatic thresholds until native qualification. A developer may supply an
explicit seconds budget for a measured scenario. Comparing reports with
different coverage or cache settings is deliberately labelled non-equivalent.
"""
import argparse
import json
import math
from pathlib import Path
import sys


def load(folder):
    folder=Path(folder)
    gate=json.loads((folder/'gate.json').read_text(encoding='utf-8'))
    coverage=json.loads((folder/'coverage.json').read_text(encoding='utf-8'))
    if gate.get('schema')!=2 or coverage.get('schema')!=1:raise ValueError('Unsupported report schema')
    if gate.get('status')!='offscreen-pass-only' or coverage.get('status')!='execution-accounted-for' or coverage.get('errors'):
        raise ValueError('Only completed gates with execution evidence can qualify timing')
    rows=gate['steps'];total=gate['seconds']
    if not isinstance(total,(int,float)) or not math.isfinite(total) or total<=0:raise ValueError('Invalid total time')
    if len({r['name'] for r in rows})!=len(rows):raise ValueError('Duplicate gate steps')
    for r in rows:
        if r['exit']!=0 or not math.isfinite(r['seconds']) or r['seconds']<0:raise ValueError('Invalid/failed step '+r['name'])
    # run_jobs emits overlapping child times and a single enclosing batch row.
    # All lane rows, including serial Python children, belong to that batch.
    phases=[{'name':r['name'],'seconds':r['seconds']} for r in rows if r.get('lane') not in ('cpu-parallel','cpu-serial')]
    if any(r.get('lane') in ('cpu-parallel','cpu-serial') for r in rows) and not any(r['name'].startswith('cpu-batch-') for r in phases):
        raise ValueError('CPU child timings lack enclosing wave')
    summed=sum(p['seconds'] for p in phases)
    if summed>total+max(0.05,len(phases)*0.001):raise ValueError('Non-overlapping phase durations exceed gate wall time')
    cases=sorted(c['case'] for c in coverage['cases'] if c['status']=='executed-exit-zero')
    if len(cases)!=len(coverage['cases']) or len(cases)!=len(set(cases)):raise ValueError('Incomplete/duplicate coverage cases')
    py=sorted((c['case'],c.get('tests'),c.get('skipped'),c.get('numeric_cases'),c.get('summary')) for c in coverage.get('python',[]))
    if any(c['status']!='executed-exit-zero' for c in coverage.get('python',[])):raise ValueError('Incomplete Python coverage')
    cache=gate['cache'];context={'scope':gate['scope'],'groups':gate.get('groups',[]),'targets':gate.get('targets',[]),
        'os':gate.get('os'),'python':gate.get('python'),'cold':cache.get('cold'),'zig-cache-reused':cache.get('reused'),
        'native_shader_cache':cache.get('native_shader_cache'),'import_shader_cache':cache.get('import_shader_cache'),
        'cases':cases,'python_cases':py}
    return {'wall_seconds':total,'phase_seconds':summed,'unattributed_seconds':max(0,total-summed),
            'phases':sorted(phases,key=lambda p:-p['seconds']),'context':context}


def compare(before,after):
    differences=[k for k,v in before['context'].items() if after['context'].get(k)!=v]
    return {'same_reported_scope_cache_and_coverage':not differences,'different_fields':differences,
            'before_seconds':before['wall_seconds'],'after_seconds':after['wall_seconds'],
            'wall_delta_seconds':after['wall_seconds']-before['wall_seconds'],
            'note':'Confirm identical workload, toolchain, machine load and cache temperature externally; report context alone does not prove benchmark equivalence.'}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('report',type=Path);p.add_argument('--baseline',type=Path)
    p.add_argument('--max-seconds',type=float,help='explicit budget for this qualified scenario')
    a=p.parse_args()
    try:
        report=load(a.report)
        if a.baseline:report['comparison']=compare(load(a.baseline),report)
        if a.max_seconds is not None:
            if not math.isfinite(a.max_seconds) or a.max_seconds<=0:raise ValueError('Invalid time budget')
            report['budget']={'seconds':a.max_seconds,'met':report['wall_seconds']<=a.max_seconds}
        print(json.dumps(report,indent=2))
        return int(('budget' in report and not report['budget']['met']) or
                   ('comparison' in report and not report['comparison']['same_reported_scope_cache_and_coverage']))
    except (OSError,ValueError,KeyError,TypeError) as e:print('Verification timing: '+str(e),file=sys.stderr);return 1

if __name__=='__main__':sys.exit(main())
