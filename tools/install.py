#!/usr/bin/env python3
"""Install the built products into one stable directory.

A running executable cannot be overwritten, but it can be renamed, which leaves
the process holding the old file while the new one takes its place. That keeps a
single install current without versioned copies.

The target is derived from LOCALAPPDATA, matching run.cmd and start-menu.cmd, so
an isolated environment deploys into that environment instead of the user's live
install. This is what keeps the release gate from writing to the real install.
"""
import os
import pathlib
import shutil
import subprocess
import time
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build' / 'bin'
CATALOGUES = ROOT / 'locales'


def default_target():
    """The install directory for the current environment.

    LOCALAPPDATA is honoured when set, which is the normal case on Windows and
    the mechanism an isolated build uses. Without it, fall back to the documented
    user location so the script still works from a bare shell.
    """
    base = os.environ.get('LOCALAPPDATA')
    if not base:
        return pathlib.Path.home() / 'AppData' / 'Local' / 'ShaderWall' / 'app'
    return pathlib.Path(base) / 'ShaderWall' / 'app'


TARGET = default_target()


def clear_superseded():
    """Drop files left aside by a previous install; in use ones stay until exit."""
    for stale in TARGET.glob('*.superseded'):
        try:
            stale.unlink()
        except OSError:
            pass


def compile_catalogues():
    """Compile the shipped catalogues into the staged products.

    The editor offers exactly the languages it finds in <exeDir>/locales, so a
    staged tree without them runs in English however the preference is set. That
    blind spot is what let an ID-keyed label render as its catalogue key: the
    developer install never loaded a catalogue at all.

    LINGUAS still decides what ships. A language removed from it must also leave
    the staged tree, or the previous build's catalogue keeps being offered.
    """
    staged = BUILD / 'locales'
    for stale in staged.glob('*.mo'):
        stale.unlink()
    if not any(CATALOGUES.glob('*.po')):
        return
    result = subprocess.run(
        [sys.executable, str(ROOT / 'tools' / 'locale_catalogs.py'), 'compile', '--out', str(staged)],
        check=False,
    )
    if result.returncode != 0:
        raise SystemExit('install: the shipped catalogues did not compile; see the failure above')


def main():
    if not (BUILD / 'ShaderWall.exe').is_file():
        print('install: no build products in build\\bin; run build.cmd first')
        return 1
    compile_catalogues()
    TARGET.mkdir(parents=True, exist_ok=True)
    clear_superseded()

    replaced = kept = 0
    for source in BUILD.rglob('*'):
        if source.is_dir():
            continue
        dest = TARGET / source.relative_to(BUILD)
        dest.parent.mkdir(parents=True, exist_ok=True)
        if dest.exists():
            # A unique name: the previous run's aside file may still be held open by
            # the running process, and Windows will not overwrite a file in use.
            aside = dest.with_name(f'{dest.name}.{os.getpid()}-{time.time_ns()}.superseded')
            try:
                os.replace(dest, aside)
            except OSError:
                # The running copy cannot even be renamed; leave it and report.
                print(f'install: cannot replace {dest.name}; close it and build again')
                continue
            replaced += 1
        else:
            kept += 1
        shutil.copy2(source, dest)
        if 'aside' in dir():
            # Drop it at once unless the running process still holds it.
            try:
                aside.unlink()
            except OSError:
                pass

    print(f'install: {TARGET} ({replaced} replaced, {kept} added)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
