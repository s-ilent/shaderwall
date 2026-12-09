#!/usr/bin/env python3
"""Qualify D3D12 offscreen batch execution against serial pixel digests.

Run after building the same shader_verify_d3d12 executable and pinned DXC DLLs.
No desktop or production configuration access. Retains all runs and failures.
"""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time

from verify_selection import catalogue, resolve_shader
from verify_workspace import atomic_json

ROOT = Path(__file__).resolve().parents[1]
FRAME = re.compile(r'FRAME-DIGEST (\d+) (\d+) ([0-9a-f]{64})')
COUNTS = re.compile(r'BATCH CATALOGUE width=(\d+) draws=(\d+) waits=(\d+) reads=(\d+)')
TIMING = re.compile(r'TIMING D3D12-DXC catalogue ([0-9.eE+-]+) ms')
PASS = 'PASS D3D12-DXC production offscreen draw/readback'


def parse_log(log, jobs, width, frames=2):
    """No duplicate, missing, out-of-range or malformed result may pass."""
    if jobs < 1 or not 1 <= width <= 4 or frames < 1:
        raise ValueError('Invalid batch qualification dimensions')
    if any(line.startswith(('FAIL D3D12-DXC:', 'D3D12 teardown:')) for line in log.splitlines()):
        raise ValueError('Native probe reported a failure or teardown error')
    expected = {(j, f) for j in range(jobs) for f in range(frames)}
    digests, counts, timing = {}, [], []
    for line in log.splitlines():
        if line.startswith('FRAME-DIGEST '):
            match = FRAME.fullmatch(line)
            if not match:
                raise ValueError('Malformed frame digest: ' + line)
            key = (int(match[1]), int(match[2]))
            if key not in expected or key in digests:
                raise ValueError(f'Duplicate or unexpected frame: {key}')
            digests[key] = match[3]
        elif line.startswith('BATCH CATALOGUE '):
            match = COUNTS.fullmatch(line)
            if not match:
                raise ValueError('Malformed batch counters: ' + line)
            counts.append(tuple(map(int, match.groups())))
        elif line.startswith('TIMING D3D12-DXC catalogue '):
            match = TIMING.fullmatch(line)
            if not match:
                raise ValueError('Malformed catalogue timing: ' + line)
            value = float(match[1])
            if not math.isfinite(value) or value < 0:
                raise ValueError('Invalid catalogue timing')
            timing.append(value)
    if set(digests) != expected:
        raise ValueError(f'Incomplete frame coverage: {len(digests)}/{len(expected)}')
    expected_counts = (width, jobs * frames, ((jobs + width - 1) // width) * frames, jobs * frames)
    if counts != [expected_counts]:
        raise ValueError(f'Unexpected batch counters: {counts}, expected {expected_counts}')
    if len(timing) != 1 or log.splitlines().count(PASS) != 1 or not log.rstrip().endswith(PASS):
        raise ValueError('Missing unique catalogue timing or final PASS')
    return {'digests': {f'{j}:{f}': digests[(j, f)] for j, f in sorted(digests)},
            'catalogue_ms': timing[0], 'draws': counts[0][1], 'waits': counts[0][2], 'reads': counts[0][3]}


def compare_frames(reference, candidate):
    if set(reference) != set(candidate):
        raise ValueError('Frame identity sets differ')
    return [key for key in reference if reference[key] != candidate[key]]


def hash_files(paths):
    result = {}
    for p in paths:
        with p.open('rb') as source:
            result[str(p)] = hashlib.file_digest(source, 'sha256').hexdigest()
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True, help='new private report directory')
    parser.add_argument('--validation-dir', type=Path, default=ROOT/'build'/'validation')
    parser.add_argument('--width', type=int, choices=(2, 3, 4), default=4)
    parser.add_argument('--repeat', type=int, default=3)
    parser.add_argument('--timeout', type=float, default=900)
    parser.add_argument('--cold', action='store_true', help='disable persistent native bytecode cache for both arms')
    args = parser.parse_args()
    if os.name != 'nt':
        parser.error('Windows D3D12 runtime required')
    if not 1 <= args.repeat <= 10 or not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error('repeat must be 1..10; timeout must be finite and positive')
    out = args.out.resolve()
    exe = args.validation_dir.resolve()/'shader_verify_d3d12.exe'
    inputs = [exe, exe.parent/'dxcompiler.dll', exe.parent/'dxil.dll', ROOT/'shaders'/'defaults.toml']
    entries, _ = catalogue(ROOT)
    shaders = list(dict.fromkeys(ROOT/resolve_shader(ROOT, 'bundled:'+row['id']) for row in sorted(entries, key=lambda row: row['id'])))
    if not shaders:
        parser.error('No bundled native shaders')
    try:
        inventory = hash_files([*inputs, *shaders])
        out.mkdir(parents=True, exist_ok=False)
    except OSError as exc:
        parser.error(str(exc))
    env = os.environ.copy()
    # Equal compiler identity and bytecode cache for both A/B arms; per-run
    # paths and the batch width do not change compiler code generation.
    for key in ('SHADERWALL_VERIFY_NATIVE_CACHE', 'SHADERWALL_VERIFY_COMPILER_CONTEXT',
                'SHADERWALL_D3D12_VERIFY_BATCH', 'SHADERWALL_D3D12_VERIFY_DEBUG', 'SHADERWALL_D3D12_VERIFY_DIGESTS',
                'LOCALAPPDATA', 'TEMP', 'TMP', 'TMPDIR'):
        env.pop(key, None)
    env['SHADERWALL_NO_INSTALL'] = '1'
    env['SHADERWALL_VERIFY_COMPILER_CONTEXT'] = hashlib.sha256(json.dumps(sorted(env.items())).encode()).hexdigest()
    if not args.cold:
        env['SHADERWALL_VERIFY_NATIVE_CACHE'] = str(out/'native-cache')
    report = {'schema': 1, 'status': 'incomplete', 'width': args.width,
              'cold_bytecode': args.cold, 'shaders': [str(p.relative_to(ROOT)) for p in shaders],
              'input_sha256': inventory, 'runs': []}
    atomic_json(out/'batch-profile.json', report)
    reference = None
    try:
        # Warm both arms; not part of timed medians. Alternate subsequent order
        # to reduce system-cache/order bias. No GPU work runs concurrently.
        for repetition in range(args.repeat + 1):
            order = (1, args.width) if repetition % 2 == 0 else (args.width, 1)
            for width in order:
                name = f'run-{repetition:02}-width-{width}'
                scratch = out/name
                scratch.mkdir()
                local = scratch/'localappdata'
                local.mkdir()
                child = dict(env, SHADERWALL_D3D12_VERIFY_BATCH=str(width), SHADERWALL_D3D12_VERIFY_DEBUG='0', SHADERWALL_D3D12_VERIFY_DIGESTS='1',
                             LOCALAPPDATA=str(local), TEMP=str(scratch), TMP=str(scratch), TMPDIR=str(scratch))
                log = out/(name+'.log')
                start = time.perf_counter()
                row = {'repetition': repetition, 'warmup': repetition == 0, 'width': width, 'log': log.name, 'exit': -1}
                report['runs'].append(row)
                with log.open('wb') as handle:
                    try:
                        row['exit'] = subprocess.run([str(exe), *map(str, shaders)], cwd=scratch, env=child,
                                                     stdout=handle, stderr=subprocess.STDOUT, timeout=args.timeout).returncode
                    except (OSError, subprocess.TimeoutExpired) as exc:
                        handle.write(str(exc).encode('utf-8', errors='replace'))
                row['seconds'] = time.perf_counter() - start
                atomic_json(out/'batch-profile.json', report)
                if row['exit']:
                    raise RuntimeError(f'{name} failed; see {log}')
                row.update(parse_log(log.read_text(encoding='utf-8', errors='replace'), len(shaders), width))
                if hash_files([*inputs, *shaders]) != inventory:
                    raise RuntimeError('Qualification inputs changed during A/B run')
                if reference is None:
                    reference = row['digests']
                mismatches = compare_frames(reference, row['digests'])
                row['mismatches'] = mismatches
                atomic_json(out/'batch-profile.json', report)
                if mismatches:
                    raise RuntimeError(f'{name}: {len(mismatches)} differing frames; see profile (investigate nondeterministic inputs, do not waive silently)')
                print(f'{name}: {row["seconds"]:.3f}s, catalogue {row["catalogue_ms"]:.1f}ms, {row["waits"]} waits, all frames match', flush=True)
        report['medians'] = {str(width): {
            key: statistics.median(r[key] for r in report['runs'] if r['width'] == width and not r['warmup'])
            for key in ('seconds', 'catalogue_ms', 'waits', 'draws', 'reads')}
            for width in (1, args.width)}
        report['status'] = 'offscreen-pixel-parity-pass'
        atomic_json(out/'batch-profile.json', report)
        return 0
    except (OSError, ValueError, RuntimeError) as exc:
        report['status'] = 'failed'
        report['error'] = str(exc)
        atomic_json(out/'batch-profile.json', report)
        print('Batch qualification:', exc, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
