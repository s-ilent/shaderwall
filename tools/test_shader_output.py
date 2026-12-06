#!/usr/bin/env python3
"""Run the native shader output regression and report what it measured.

The C++ probe renders through the production wrapper and production parameter
packing, and compares actual pixels. This wrapper exists so the result is
visible in the verification log rather than hidden behind an exit code.
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    if len(sys.argv) != 3:
        print('usage: test_shader_output.py PROBE SHADER_DIR', file=sys.stderr)
        return 2
    probe = Path(sys.argv[1])
    shaders = Path(sys.argv[2])
    if not probe.is_file():
        print(f'ShaderWall: missing probe {probe}', file=sys.stderr)
        return 1
    if not shaders.is_dir():
        print(f'ShaderWall: missing shader directory {shaders}', file=sys.stderr)
        return 1
    run = subprocess.run([str(probe), str(shaders)], cwd=ROOT, capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.stderr.write(run.stderr)
    return run.returncode


if __name__ == '__main__':
    sys.exit(main())
