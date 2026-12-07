#!/usr/bin/env python3
"""Run and audit matched ShaderWall desktop benchmark blocks. Standard library only."""
from __future__ import annotations
import argparse
import csv
import hashlib
import itertools
import json
import math
import os
from pathlib import Path
import statistics
import struct
import subprocess
import sys
import time

BACKENDS = {'A': 'ShaderWall.exe', 'B': 'ShaderWallD3D12.exe', 'C': 'ShaderWallD3D12DXC.exe'}
ORDERS = ('ABC', 'BCA', 'CAB', 'ACB', 'CBA', 'BAC')
KINDS = ['idle', 'solid', 'idle', 'shader', 'idle', 'resident', 'idle']
METRICS = ('gpu_draw_ms', 'cpu_submit_ms', 'present_ms', 'frame_interval_ms', 'board_watts',
           'process_cpu_one_core_pct', 'working_set_mib', 'local_vram_mib', 'graphics_mhz', 'memory_mhz')
PROFILES = {
    'smoke': [('aurora.hlsl', 20, .5, 'sdr')],
    'core': [('aurora.hlsl', 20, 1, 'sdr'), ('static-gradient.hlsl', 20, 1, 'sdr'),
             ('horizon.hlsl', 20, 1, 'sdr'), ('hdr-aurora.hlsl', 20, 1, 'sdr'),
             ('culture.swg', 20, .5, 'sdr')],
    'extended': [('aurora.hlsl', f, s, 'sdr') for f, s in itertools.product((10, 20, 30, 60), (.5, 1))]
                + [('hdr-aurora.hlsl', 20, 1, mode) for mode in ('sdr', 'linear', 'scrgb', 'pq')]
                + [('culture.swg', 20, s, 'sdr') for s in (.5, 1)],
}
MODE = {'sdr': ['--sdr', '--standard-sdr'], 'linear': ['--sdr', '--high-precision-sdr'],
        'scrgb': ['--hdr', '--fp16-hdr'], 'pq': ['--hdr', '--packed-hdr']}
EXPECTED_SURFACE = {'sdr': ('sRGB-SDR', 'B8G8R8A8_UNORM'),
                    'linear': ('scRGB-linear-relative-white-SDR', 'R16G16B16A16_FLOAT'),
                    'scrgb': ('scRGB-linear-Rec709-80nit', 'R16G16B16A16_FLOAT'),
                    'pq': ('PQ-Rec2020-ST2084', 'R10G10B10A2_UNORM')}


def sha(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as f:
        for b in iter(lambda: f.read(1024*1024), b''):
            h.update(b)
    return h.hexdigest()


def dump(path, obj):
    tmp = path.with_suffix(path.suffix+'.tmp')
    tmp.write_text(json.dumps(obj, indent=2, allow_nan=False)+'\n', encoding='utf-8')
    tmp.replace(path)


def container_kind(data):
    if len(data) < 32 or data[:4] != b'DXBC':
        return 'invalid'
    size, count = struct.unpack_from('<II', data, 24)
    if not 32 <= size <= len(data) or count > (size-32)//4:
        return 'invalid'
    kinds = set()
    for i in range(count):
        off, = struct.unpack_from('<I', data, 32+4*i)
        if off < 32+count*4 or off > size-8:
            return 'invalid'
        tag, n = struct.unpack_from('<4sI', data, off)
        if n > size-off-8:
            return 'invalid'
        if tag in (b'SHDR', b'SHEX'):
            kinds.add('DXBC')
        elif tag == b'DXIL':
            kinds.add('DXIL')
    return next(iter(kinds)) if len(kinds) == 1 else 'invalid'


def make_plan(args):
    if not 1 <= args.rounds <= 20 or not 5 <= args.phase_seconds <= 600 or not 2 <= args.warmup < args.phase_seconds-2:
        raise ValueError('rounds 1..20; phase 5..600; resident warmup >=2 and < phase-2')
    if args.monitor != 'primary' and (not args.monitor.isdecimal()):
        raise ValueError('monitor must be primary or a numeric index')
    if args.cooldown < 0 or not math.isfinite(args.cooldown):
        raise ValueError('cooldown must be nonnegative and finite')
    if args.backends not in ('AB', 'ABC'):
        raise ValueError('backends must be AB or ABC')
    runs = []
    for rnd in range(args.rounds):
        for ci, (name, fps, scale, mode) in enumerate(PROFILES[args.profile]):
            order = ORDERS[rnd % len(ORDERS)] if args.backends == 'ABC' else ('AB' if rnd % 2 == 0 else 'BA')
            for backend in order:
                rid = f'c{ci:02d}-r{rnd:02d}-{backend}'
                source = (args.shaders/name).resolve()
                exe = (args.bin/BACKENDS[backend]).resolve()
                command = [str(exe), '--no-config', '--shader', str(source), '--monitor', args.monitor,
                           '--fps', str(fps), '--scale', str(scale), *MODE[mode], '--pause', '--no-recovery',
                           '--benchmark', '--resident', '--repeat', '1', '--phase-seconds', str(args.phase_seconds),
                           '--warmup', str(args.warmup), '--output', str((args.out/rid/'run').resolve())]
                runs.append(dict(id=rid, case=ci, round=rnd, backend=backend, source=str(source), fps=fps, scale=scale,
                                 mode=mode, argv=command))
    return dict(schema=1, profile=args.profile, phase_seconds=args.phase_seconds, warmup=args.warmup,
                monitor=args.monitor, cooldown=args.cooldown, rounds=args.rounds, backends=args.backends,
                estimated_active_seconds=len(runs)*7*args.phase_seconds, runs=runs)


def process_guard():
    # Never kill a process or alter a power/monitor setting. Check immediately before each block.
    p = subprocess.run(['tasklist', '/FO', 'CSV', '/NH'], capture_output=True, text=True, check=True)
    busy = [row[0] for row in csv.reader(p.stdout.splitlines()) if row and row[0].lower().startswith('shaderwall')
            and row[0].lower().endswith(('.exe', '.scr'))]
    if busy:
        raise RuntimeError('Close ShaderWall desktop/editor/saver before testing: '+', '.join(busy))


def environment():
    env = {'platform': sys.platform, 'windows': str(sys.getwindowsversion()), 'time_utc': time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())}
    for key, cmd in [('nvidia_smi', ['nvidia-smi', '--query-gpu=uuid,pci.bus_id,name,driver_version,vbios_version', '--format=csv']),
                     ('power_scheme', ['powercfg', '/GETACTIVESCHEME'])]:
        try:
            p = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
            env[key] = {'returncode': p.returncode, 'stdout': p.stdout, 'stderr': p.stderr}
        except (OSError, subprocess.TimeoutExpired) as e:
            env[key] = {'unavailable': str(e)}
    return env


def execute(plan, root, note):
    if sys.platform != 'win32':
        raise RuntimeError('actual desktop execution requires Windows')
    process_guard()
    # Refuse partial or stale runs. Record exact product and source identities before the first block.
    files = {Path(r[k]) for r in plan['runs'] for k in ('source',)} | {Path(r['argv'][0]) for r in plan['runs']}
    if 'C' in plan['backends']:
        directory = Path(next(r['argv'][0] for r in plan['runs'] if r['backend'] == 'C')).parent
        files |= {directory/name for name in ('dxcompiler.dll', 'dxil.dll', 'DXC-manifest.json')}
    if 'C' in plan['backends']:
        manifest = json.loads((directory/'DXC-manifest.json').read_text())
        if manifest.get('tag') != 'v1.9.2602' or manifest.get('archive_sha256') != 'a1e89031421cf3c1fca6627766ab3020ca4f962ac7e2caa7fab2b33a8436151e':
            raise RuntimeError('Unexpected pinned DXC release')
        for name in ('dxcompiler.dll', 'dxil.dll'):
            expected = [digest for rel,digest in manifest['files'].items() if Path(rel).name == name]
            if len(expected) != 1 or sha(directory/name) != expected[0]:
                raise RuntimeError('DXC installed file hash mismatch: '+name)
    plan['file_sha256'] = {str(p): sha(p) for p in sorted(files)}
    plan['environment'] = environment()
    plan['note'] = note
    root.mkdir(parents=True, exist_ok=False)
    dump(root/'plan.json', plan)
    for r in plan['runs']:
        process_guard()
        for path, digest in plan['file_sha256'].items():
            if sha(path) != digest:
                raise RuntimeError('Input changed during comparison: '+path)
        directory = root/r['id']
        directory.mkdir()
        dump(directory/'invocation.json', r)
        print('Running', r['id'], r['source'], flush=True)
        start = time.monotonic()
        with (directory/'stdout.log').open('wb') as stdout:
            try:
                p = subprocess.run(r['argv'], stdout=stdout, stderr=subprocess.STDOUT,
                                   cwd=str(Path(r['argv'][0]).parent),
                                   timeout=7*plan['phase_seconds']+180, creationflags=subprocess.CREATE_NO_WINDOW,
                                   env={**os.environ, 'SHADERWALL_BENCH_IDENTITY': '1'})
                status = dict(returncode=p.returncode, elapsed_s=time.monotonic()-start)
            except subprocess.TimeoutExpired:
                status = dict(returncode=None, timeout=True, elapsed_s=time.monotonic()-start)
        dump(directory/'status.json', status)
        if status['returncode'] != 0:
            raise RuntimeError('Benchmark failed: '+r['id']+'; evidence retained')
        time.sleep(plan['cooldown'])


def number(x):
    return isinstance(x, (float, int)) and not isinstance(x, bool) and math.isfinite(x)


def stat(p, key, field='mean'):
    s = p.get(key, {})
    x = s.get(field)
    return x if number(x) and s.get('n', 0) > 0 else None


def valid_power(p):
    return stat(p, 'board_watts') is not None and p['board_watts']['n'] >= max(3, math.floor(p['duration_s']*.6))


def identity(directory, expected_kind):
    files = {f.name: sha(f) for f in directory.iterdir() if f.is_file()}
    fixed = {'vertex.bin', 'pass-4.bin', 'adapter.txt', 'monitor.txt', 'extent.txt', 'display.bin', 'wrapped-vs.hlsl', 'wrapped-4.hlsl'}
    if not fixed <= files.keys():
        raise ValueError('identity artifacts missing: '+str(fixed-files.keys()))
    programs = {name: digest for name, digest in files.items() if name == 'vertex.bin' or name.startswith('pass-') and name.endswith('.bin')}
    for name in programs:
        if name.startswith('pass-') and 'wrapped-'+name[5:-4]+'.hlsl' not in files:
            raise ValueError('Missing wrapped pass source: '+name)
    if any(container_kind((directory/name).read_bytes()) != expected_kind for name in programs):
        raise ValueError('Unexpected shader container kind')
    return dict(programs=programs, context={k:v for k,v in files.items() if k not in programs})


def audit_csv(directory, phases):
    # Check that summary counts agree with the event logs. Late GPU samples may
    # have different arrival order; match by phase/frame, not CSV row order.
    events = [dict(present=set(), gpu=set(), **{f'gpu_pass_{i}':set() for i in range(5)}) for _ in phases]
    with (directory/'run-frames.csv').open(newline='',encoding='utf-8') as f:
        for row in csv.DictReader(f):
            i = int(row['phase']); frame = int(row['frame']); event = row['event']
            if not 0 <= i < len(phases) or frame < 0 or event not in events[i] or frame in events[i][event]:
                raise ValueError('Invalid or duplicate frame event')
            events[i][event].add(frame)
    for p,e in zip(phases,events):
        if len(e['present']) != p['presents'] or len(e['gpu']) != p['gpu_draw_ms']['n'] or not e['gpu'] <= e['present']:
            raise ValueError('Frame CSV / summary count or identity mismatch')
        for i in range(5):
            actual = e[f'gpu_pass_{i}']
            if len(actual) != p['gpu_pass_ms'][i]['n'] or not actual <= e['present']:
                raise ValueError('Pass CSV / summary count or identity mismatch')
    watts = [[] for _ in phases]
    with (directory/'run-telemetry.csv').open(newline='',encoding='utf-8') as f:
        for row in csv.DictReader(f):
            i = int(row['phase'])
            if not 0 <= i < len(phases): raise ValueError('Invalid telemetry phase')
            if row['board_watts']:
                if not math.isfinite(float(row['board_watts'])): raise ValueError('Nonfinite board power')
                watts[i].append(float(row['board_watts']))
    if [len(v) for v in watts] != [p['board_watts']['n'] for p in phases]:
        raise ValueError('Telemetry CSV / summary count mismatch')
    for p, values in zip(phases, watts):
        if values and (not number(p['board_watts']['mean']) or not math.isclose(statistics.mean(values),p['board_watts']['mean'],rel_tol=1e-7,abs_tol=1e-7)):
            raise ValueError('Telemetry CSV / summary power mean mismatch')

def inspect_run(root, plan, r):
    directory = root/r['id']
    status = json.loads((directory/'status.json').read_text())
    summary = json.loads((directory/'run-summary.json').read_text())
    errors = []
    if status.get('returncode') != 0 or summary.get('complete') is not True:
        errors.append('incomplete process/report')
    if (summary.get('phase_s'), summary.get('warmup_s')) != (plan['phase_seconds'], plan['warmup']):
        errors.append('duration configuration mismatch')
    if (summary.get('output_color_space'), summary.get('swapchain_format')) != EXPECTED_SURFACE[r['mode']]:
        errors.append('actual presentation differs from requested mode')
    if summary.get('foreground_pause') is not True:
        errors.append('foreground pause not enabled')
    phases = summary['phases']
    audit_csv(directory, phases)
    if [p.get('kind') for p in phases] != KINDS:
        raise ValueError('unexpected phase sequence')
    source = list(directory.glob('run-shader.*'))
    if len(source) != 1 or sha(source[0]) != plan['file_sha256'][r['source']]:
        errors.append('shader snapshot mismatch')
    ids = {}
    values = {}
    expected_duration = plan['phase_seconds']-plan['warmup']
    expected_kind = 'DXIL' if r['backend']=='C' else 'DXBC'
    for i,p in enumerate(phases):
        kind = p['kind']
        if p.get('complete') is not True or p.get('config') != 0 or p.get('repeat') != 0:
            errors.append(f'phase {i} incomplete or wrong repeat/config')
        if (p['fps'], p['scale']) != (r['fps'], r['scale']):
            errors.append(f'phase {i} FPS/scale mismatch')
        if not number(p['duration_s']) or abs(p['duration_s']-expected_duration)>max(1, .05*expected_duration):
            errors.append(f'phase {i} duration mismatch')
        if p['paused_s'] > .1:
            errors.append(f'phase {i} interrupted by pause')
        if kind == 'idle':
            if p['presents'] != 0:
                errors.append(f'phase {i} idle presents')
            continue
        ids[kind] = identity(directory/f'run-identity-{i}', expected_kind)
        if kind == 'resident':
            if p['presents'] or p.get('resident_primed') is not True:
                errors.append('resident not primed or presenting during measurement')
        else:
            if not number(p['present_rate']) or abs(p['present_rate']/r['fps']-1) > .02:
                errors.append(f'{kind} cadence outside 2%')
            if not p['presents'] or p['gpu_draw_ms']['n'] < .95*p['presents'] or p['timing_rejected']:
                errors.append(f'{kind} GPU timing coverage/rejection')
            if p['missed_deadlines'] > max(1, .02*p['presents']):
                errors.append(f'{kind} missed deadlines')
        data = {m: stat(p,m) for m in METRICS}
        data.update({m+'_p95': stat(p,m,'p95') for m in ('gpu_draw_ms','cpu_submit_ms','frame_interval_ms')})
        data['present_rate'] = p['present_rate']
        for pass_id, pass_series in enumerate(p['gpu_pass_ms']):
            data[f'pass_{pass_id}_gpu_ms'] = stat({'pass': pass_series}, 'pass')
        data['board_watts'] = data['board_watts'] if valid_power(p) else None
        before, after = phases[i-1], phases[i+1]
        data['idle_drift_w'] = after['board_watts']['mean']-before['board_watts']['mean'] if valid_power(before) and valid_power(after) else None
        data['incremental_watts'] = (data['board_watts']-(before['board_watts']['mean']+after['board_watts']['mean'])/2
                                     if data['board_watts'] is not None and data['idle_drift_w'] is not None else None)
        # Excessive drift invalidates power only, not GPU/cadence/CPU observations.
        if data['idle_drift_w'] is not None and abs(data['idle_drift_w']) > 5:
            data['incremental_watts'] = None
        data['incremental_j_per_present'] = (data['incremental_watts']/p['present_rate']
            if data['incremental_watts'] is not None and kind != 'resident' and p['present_rate'] > 0 else None)
        values[kind] = data
    if ids['shader'] != ids['resident']:
        errors.append('shader/resident identity differs')
    # Source may have equivalent bytes but actual device/monitor/display facts must also match.
    return dict(errors=errors, identity=ids, values=values, context=dict(pci=summary.get('pci'),
        version=summary.get('version'), width=summary['output_width'], height=summary['output_height'],
        format=summary['swapchain_format'], color=summary['output_color_space']))


def pair(left, right, left_backend, right_backend):
    if left['errors'] or right['errors']:
        return {'errors': left['errors']+right['errors'], 'deltas': {}}
    if left['context'] != right['context']:
        return {'errors': ['report context mismatch'], 'deltas': {}}
    for kind in ('solid', 'shader', 'resident'):
        a,b = left['identity'][kind], right['identity'][kind]
        if a['context'] != b['context'] or a['programs'].keys() != b['programs'].keys():
            return {'errors': [kind+' resource/adapter/extent identity mismatch'], 'deltas': {}}
        if (left_backend,right_backend)==('A','B') and a['programs'] != b['programs']:
            return {'errors': [kind+' DXBC bytes differ; API-only comparison invalid'], 'deltas': {}}
    out = {}
    for kind in ('solid','shader','resident'):
        a,b = left['values'][kind],right['values'][kind]
        out[kind] = {key: b[key]-a[key] for key in a if key in b and number(a[key]) and number(b[key])}
    return {'errors': [], 'deltas': out}


def analyze(root):
    plan = json.loads((root/'plan.json').read_text())
    runs = {}
    for r in plan['runs']:
        try:
            runs[r['id']] = inspect_run(root, plan, r)
        except (OSError, ValueError, KeyError, TypeError, IndexError) as e:
            runs[r['id']] = {'errors':[str(e)], 'identity':{}, 'values':{}}
    grouped = {}
    for r in plan['runs']:
        grouped.setdefault((r['case'],r['round']), {})[r['backend']] = runs[r['id']]
    pairs, samples = [], {}
    for (case,rnd), group in grouped.items():
        for a,b in [('A','B'),('B','C')]:
            if a not in group or b not in group: continue
            result = pair(group[a],group[b],a,b)
            pairs.append(dict(case=case,round=rnd,comparison=a+'→'+b,**result))
            for kind, data in result['deltas'].items():
                for metric,d in data.items():
                    samples.setdefault((case,a+'→'+b,kind,metric),[]).append(d)
    aggregate = [dict(case=k[0],comparison=k[1],kind=k[2],metric=k[3],n=len(v),median=statistics.median(v),
                      minimum=min(v),maximum=max(v),values=v) for k,v in sorted(samples.items())]
    result = dict(schema=1, runs=runs, pairs=pairs, aggregate=aggregate,
                  note='Paired differences right minus left; negative power deltas retained. No automatic go/no-go verdict.')
    dump(root/'comparison.json',result)
    with (root/'comparison.csv').open('w',newline='',encoding='utf-8') as f:
        writer = csv.DictWriter(f,fieldnames=['case','comparison','kind','metric','n','median','minimum','maximum','values'])
        writer.writeheader();writer.writerows(aggregate)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest='command',required=True)
    run=sub.add_parser('run')
    run.add_argument('--bin', type=Path, default=Path('build/bin'))
    run.add_argument('--shaders',type=Path,default=Path('shaders'))
    run.add_argument('--out',type=Path,required=True)
    run.add_argument('--profile',choices=PROFILES,default='core')
    run.add_argument('--backends',choices=('AB','ABC'),default='ABC')
    run.add_argument('--rounds',type=int,default=3)
    run.add_argument('--monitor',default='primary')
    run.add_argument('--phase-seconds',type=int,default=45)
    run.add_argument('--warmup',type=int,default=15)
    run.add_argument('--cooldown',type=float,default=20)
    run.add_argument('--execute',action='store_true')
    run.add_argument('--note',default='')
    review=sub.add_parser('analyze');review.add_argument('root',type=Path)
    a=p.parse_args()
    try:
        if a.command=='run':
            plan=make_plan(a)
            if not a.execute:
                print(json.dumps(plan,indent=2));return 0
            execute(plan,a.out,a.note)
            result=analyze(a.out)
        else: result=analyze(a.root)
        invalid=sum(bool(p['errors']) for p in result['pairs'])
        print(f"Paired blocks: {len(result['pairs'])}; rejected: {invalid}; comparison.json and comparison.csv written")
        return int(invalid>0 or not result['pairs'])
    except (OSError,ValueError,RuntimeError,KeyError,subprocess.SubprocessError) as e:
        print(str(e),file=sys.stderr);return 1

if __name__=='__main__': raise SystemExit(main())
