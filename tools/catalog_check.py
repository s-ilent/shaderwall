"""Catalogue validation shared by packaging and the release gate.

The runtime applies the full schema in ``src/defaults_config.h``: id syntax and
length, title form, duplicate ids/titles/filenames, the entry bound, unknown
fields and filename syntax. Packaging used to check only field presence,
duplicate ids and referenced files, so a catalogue could pass packaging and be
rejected on first launch.

Those rules are not duplicated here. ``build/validation/defaults_config_test.exe``
already links the production parser and accepts a directory holding
``defaults.toml`` beside the shader files, so that executable is the oracle. A
temporary directory is assembled from the exact bytes under review, which means
the check applies to what will actually ship rather than to the source tree.
"""
import os
import subprocess
import tempfile
import tomllib
from pathlib import Path


def python_checks(raw):
    """Structural checks that need no compiler.

    These run in addition to the oracle. They cover the packaging question (which
    files the catalogue names) and keep a readable error when the oracle is
    absent; they are deliberately not a second implementation of the schema.
    """
    try:
        data = tomllib.loads(raw.decode('utf-8'))
    except (UnicodeError, tomllib.TOMLDecodeError) as e:
        raise ValueError(f'malformed catalogue: {e}') from e
    if data.get('version') != 1:
        raise ValueError('version mismatch')
    default = data.get('default')
    bundled = data.get('bundled')
    if not isinstance(default, dict) or not isinstance(bundled, list) or not bundled:
        raise ValueError('requires [default] and [[bundled]]')
    entries = {}
    files = []
    for item in bundled:
        if not isinstance(item, dict) or not all(isinstance(item.get(k), str) for k in ('id', 'file', 'title')):
            raise ValueError('malformed bundled entry')
        if item['id'] in entries:
            raise ValueError(f"duplicate bundled id: {item['id']}")
        entries[item['id']] = item
    for mode in ('sdr', 'hdr'):
        if default.get(mode) not in entries:
            raise ValueError(f'default {mode} names no bundled entry')
        name = entries[default[mode]]['file']
        if name not in files:
            files.append(name)
    for item in entries.values():
        if item['file'] not in files:
            files.append(item['file'])
    return {'files': files, 'default': default, 'entries': entries}


def oracle(root, raw, payloads):
    """Run the production parser over ``raw`` and its payload bytes.

    ``payloads`` maps a catalogue filename to the bytes that will ship with it.
    Returns 'validated', or None when the executable is not built so the caller
    can report the oracle as unavailable rather than accepting the catalogue.
    """
    # SHADERWALL_CATALOG_ORACLE lets a test or an out-of-tree gate name the built
    # parser without inventing a second implementation of the schema.
    exe = Path(os.environ.get('SHADERWALL_CATALOG_ORACLE') or Path(root) / 'build' / 'validation' / 'defaults_config_test.exe')
    if not exe.is_file():
        return None
    with tempfile.TemporaryDirectory(prefix='shaderwall-catalog-') as tmp:
        target = Path(tmp)
        (target / 'defaults.toml').write_bytes(raw)
        for name, blob in payloads.items():
            (target / name).write_bytes(blob)
        try:
            result = subprocess.run([str(exe), str(target)], capture_output=True, text=True, timeout=120)
        except (OSError, subprocess.SubprocessError) as e:
            raise ValueError(f'catalogue oracle did not run: {e}') from e
    if result.returncode != 0:
        detail = (result.stderr or result.stdout or '').strip().splitlines()
        raise ValueError('production parser rejected the catalogue: ' + (detail[-1] if detail else f'exit {result.returncode}'))
    return 'validated'


def validate(root, raw, payloads):
    """Structural checks, then the production parser over the same bytes."""
    catalog = python_checks(raw)
    missing = [name for name in catalog['files'] if name not in payloads]
    if missing:
        raise ValueError('catalogue names files that will not ship: ' + ', '.join(sorted(missing)))
    catalog['oracle'] = oracle(root, raw, payloads) or 'unavailable'
    return catalog
