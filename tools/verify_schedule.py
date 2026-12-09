"""Bounded CPU-only verification scheduling; unknown jobs run serially.

The gate owns the build and phase order. GPU, display, timing and fixture-
producing validators remain outside the worker pool. Every process has its
own log and temporary/configuration directory; no runtime result is cached.
"""
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import os
from pathlib import Path
import re
import subprocess
import time
from verify_selection import D3D12_POLICY_TESTS

# Only tests inspected to use local inputs, not desktop/GPU or elapsed-time
# assertions. Match the exact invocations in the standalone batch validators.
CPU_TESTS = {
    'settings': ('settings_test',),
    'shader': ('shader_cache_test', 'readback_batch_test'),
    'dxc': D3D12_POLICY_TESTS,
    'policy-extra': ('batch_replay_mock_test', 'deployment_names_test', 'shader_container_test'),
    'multi': ('multi_test', 'resolution_test'),
    'saver': ('saver_test',),
    'static': ('static_test', 'static_policy_test', 'animation_clock_test', 'animation_metadata_test'),
    'performance': ('performance_test', 'visibility_test'),
    'editor': ('editor_layout_test', 'ui_layout_test', 'diagnostic_test', 'theme_test'),
}
# Each uses private temp directories or read-only project fixtures. Keep all
# native CLI integrations and unknown/new tests serial. No test is omitted.
PARALLEL_PYTHON = frozenset({
    'test_compiler.py', 'test_compare_pages.py', 'test_graph_inputs.py',
    'test_culture.py', 'test_package.py', 'test_strata_audit.py',
    'test_imgui_dependency.py', 'test_gt7.py',
})


@dataclass(frozen=True)
class Job:
    name: str
    argv: tuple
    parallel: bool = False
    timeout: int = 900


def workers(env, count):
    try:
        requested = int(env.get('SHADERWALL_JOBS', '4') or '4')
    except ValueError:
        requested = 4
    return max(1, min(requested, 8, os.cpu_count() or 1, count or 1))


# Standalone scripts have a different execution contract from unittest modules.
# shader_output is always owned by validate_hdr.cmd with fixture arguments.
PYTHON_WRAPPERS = frozenset({'test_shader_output.py'})
PYTHON_STANDALONE = frozenset({'test_gt7.py'})


def python_jobs(root, python):
    root = Path(root)
    folder = root / 'tools'
    standalone = [Job('python-' + p.stem, (python, str(p.resolve())), p.name in PARALLEL_PYTHON)
                  for p in sorted(folder.glob('test_*.py')) if p.is_file() and p.name in PYTHON_STANDALONE]
    # Nested suites need original discovery, plus any explicitly owned scripts.
    if any(p.is_dir() and (p / '__init__.py').is_file() for p in folder.iterdir()):
        return [Job('python-tests', (python, '-m', 'unittest', 'discover', '-s', 'tools', '-p', 'test_*.py')), *standalone]
    return [Job('python-' + p.stem, (python, '-m', 'unittest', 'discover', '-s', 'tools', '-p', p.name), p.name in PARALLEL_PYTHON)
            for p in sorted(folder.glob('test_*.py')) if p.is_file() and p.name not in PYTHON_WRAPPERS | PYTHON_STANDALONE] + standalone


def native_jobs(val_dir, groups):
    return [Job('cpu-' + binary, (str(Path(val_dir) / (binary + '.exe')),), True)
            for group in groups for binary in CPU_TESTS.get(group, ())]


def run_jobs(jobs, cwd, env, out):
    jobs = list(jobs)
    out = Path(out)
    if len({j.name for j in jobs}) != len(jobs) or any(not re.fullmatch(r'[A-Za-z0-9_-]+', j.name) for j in jobs):
        raise ValueError('Invalid or duplicate verification job name')
    if not jobs:
        return []
    scratch = out / 'cpu-scratch'
    scratch.mkdir(exist_ok=True)

    def run(job):
        start = time.perf_counter()
        folder = scratch / job.name
        folder.mkdir()  # do not reuse another job's state
        appdata = folder / 'localappdata'
        appdata.mkdir()
        child = dict(env, TEMP=str(folder), TMP=str(folder), TMPDIR=str(folder), LOCALAPPDATA=str(appdata))
        log = out / (job.name + '.log')
        code = -1
        with log.open('wb') as handle:
            try:
                code = subprocess.run(job.argv, cwd=cwd, env=child, stdout=handle,
                                      stderr=subprocess.STDOUT, timeout=job.timeout).returncode
            except (OSError, subprocess.TimeoutExpired) as exc:
                handle.write(str(exc).encode('utf-8', errors='replace'))
        return {'name': job.name, 'exit': code, 'seconds': round(time.perf_counter()-start, 6), 'log': log.name,
                'argv': list(job.argv), 'lane': 'cpu-parallel' if job.parallel else 'cpu-serial'}

    # Complete the parallel wave before starting unknown/serial jobs. This
    # avoids resource interference, and failures never discard sibling logs.
    parallel = [job for job in jobs if job.parallel]
    serial = [job for job in jobs if not job.parallel]
    results = {}
    with ThreadPoolExecutor(max_workers=workers(env, len(parallel))) as pool:
        for row in pool.map(run, parallel):
            results[row['name']] = row
    for job in serial:
        row = run(job)
        results[row['name']] = row
    return [results[job.name] for job in jobs]
