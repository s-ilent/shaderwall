#!/usr/bin/env python3
"""Record repeated verification commands without altering their source or caches.

Use an isolated checkout for cold scenarios, and repeat the identical command for
warm scenarios. This driver never cleans a repository or runs a live wallpaper.
"""
import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True, help='new report directory')
    parser.add_argument('--label', required=True)
    parser.add_argument('--cwd', type=Path, default=Path.cwd())
    parser.add_argument('--repeat', type=int, default=2)
    parser.add_argument('--timeout', type=float, default=3600)
    parser.add_argument('command', nargs=argparse.REMAINDER)
    a = parser.parse_args()
    command = a.command[1:] if a.command[:1] == ['--'] else a.command
    if not command or a.repeat < 1 or a.timeout <= 0:
        parser.error('a command, positive repeat and timeout are required')
    cwd = a.cwd.resolve()
    a.out.mkdir(parents=True, exist_ok=False)
    out = a.out.resolve()
    def git(*args):
        proc = subprocess.run(['git', *args], cwd=cwd, capture_output=True, text=True, errors='replace')
        return proc.stdout.strip() if not proc.returncode else None
    report = {'schema': 1, 'label': a.label, 'cwd': str(cwd), 'os': platform.platform(),
              'python': sys.version, 'logical_cpus': os.cpu_count(), 'commit': git('rev-parse', 'HEAD'),
              'worktree_status': git('status', '--porcelain'), 'command': command, 'runs': []}
    argv = command
    if os.name == 'nt' and Path(command[0]).suffix.lower() in ('.cmd', '.bat'):
        # Only accepts a developer-supplied trusted command, never external input.
        argv = [os.environ.get('ComSpec', 'cmd.exe'), '/d', '/c', *command]
    for i in range(a.repeat):
        log = out / f'run-{i+1:02}.log'
        start = time.perf_counter()
        code = 127
        with log.open('wb') as f:
            try:
                code = subprocess.run(argv, cwd=cwd, stdout=f, stderr=subprocess.STDOUT,
                                      timeout=a.timeout).returncode
            except (OSError, subprocess.TimeoutExpired) as exc:
                f.write((str(exc)+'\n').encode('utf-8', errors='replace'))
        row = {'run': i+1, 'seconds': time.perf_counter()-start, 'exit': code, 'log': log.name}
        report['runs'].append(row)
        temp = out / 'profile.json.tmp'
        temp.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
        os.replace(temp, out / 'profile.json')
        print(f'{a.label} #{i+1}: {row["seconds"]:.3f}s (exit {code})', flush=True)
        if code:
            return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
