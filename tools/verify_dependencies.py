"""Positive-only, compiler-trace-based translation-unit cache.

A cache hit is conditional on the exact previous include closure, compiler
configuration and include-search namespace. A missing/incomplete trace is a
miss, never a reason to skip analysis. Directory names are intentionally
conservative: a new/removed name can change include search or __has_include.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import time
import platform
import sys
from functools import lru_cache

from verify_workspace import atomic_json

SCHEMA = 2
GENERATED = {'.git', '.zig-cache', 'zig-out', 'build', 'build-default', 'dist',
             'validation', '__pycache__'}
MSVC_PREFIX = 'Note: including file:'
CLANG_TRACE = re.compile(r'^\.+\s+(.+?)\s*$')
# Time-dependent macro expansions cannot be reused just because bytes match.
VOLATILE = re.compile(rb'\b__(?:DATE|TIME|TIMESTAMP)__\b')
# A project may probe optional files outside the enumerated namespace. Treat
# macro-driven probes and absolute includes conservatively rather than guessing.
PROBE = re.compile(rb'\b__(?:has_include(?:_next)?|has_embed)\s*\(\s*([^\n)]*)')
DIRECTIVE = re.compile(rb'^\s*#\s*(?:include(?:_next)?|import|embed)\s+([^\n]+)', re.M)


def canonical(path):
    return os.path.normcase(str(Path(path).resolve()))


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, ensure_ascii=True,
                                     separators=(',', ':')).encode()).hexdigest()


def file_digest(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def within(path, root):
    try:
        return os.path.commonpath([path, root]) == root
    except ValueError:  # distinct Windows drives
        return False


def include_namespace(root, include_roots):
    """Fingerprint names, not contents; unrelated shader edits do not invalidate.

    The namespace includes all project files (arbitrary suffixes are legal
    #includes) and configured SDK/include roots. Do not follow directory links:
    trace entries outside the inventory cannot be cached. Unreadable roots are
    not evidence of absence, so disable reuse altogether.
    """
    project = canonical(root)
    roots = sorted({project, *(canonical(p) for p in include_roots if p)})
    names = set()
    failed = []
    for base in roots:
        if base != project and within(base, project):
            continue  # project walk already covers it, except generated roots
        if not Path(base).is_dir():
            # Absence matters; if this directory later appears, key changes.
            names.add(('missing-root', base))
            continue
        def onerror(exc):
            failed.append(str(exc))
        for folder, dirs, files in os.walk(base, onerror=onerror, followlinks=False):
            if base == project and os.path.normcase(folder) == project:
                dirs[:] = [d for d in dirs if d not in GENERATED]
                files = [f for f in files if f != '.git']
            dirs[:] = [d for d in dirs if d != '__pycache__']
            # Preserve lexical names (not just symlink targets), to detect a
            # shadowing include or a changed alias.
            linked_dirs = []
            for name in dirs + files:
                p = Path(folder) / name
                try:
                    if p.is_symlink() or getattr(p, 'is_junction', lambda: False)():
                        failed.append(f'linked namespace member: {p}')
                        if name in dirs:
                            linked_dirs.append(name)
                    else:
                        names.add(('path', os.path.normcase(str(p))))
                except OSError as exc:
                    failed.append(str(exc))
            dirs[:] = [d for d in dirs if d not in linked_dirs]
    return (None if failed else digest(sorted(names)),
            {name for kind, name in names if kind == 'path'}, roots)


def trace_paths(output, style, cwd):
    """Parse compiler-emitted paths; None is an ambiguous or unsupported trace."""
    dependencies = set()
    for line in output.splitlines():
        if style == 'msvc':
            stripped = line.lstrip()
            if not stripped.startswith(MSVC_PREFIX):
                continue
            name = stripped[len(MSVC_PREFIX):].strip()
        elif style == 'clang':
            match = CLANG_TRACE.match(line)
            if not match:
                continue
            name = match[1]
            if name.endswith(' (framework directory)'):
                name = name[:-len(' (framework directory)')]
        else:
            raise ValueError(f'unknown include trace {style}')
        if not name:
            return None
        path = Path(name)
        if not path.is_absolute():
            path = Path(cwd) / path
        try:
            if not path.is_file():
                return None
            dependencies.add(canonical(path))
        except OSError:
            return None
    # Even for a TU with no includes, do not interpret an empty trace as proof
    # the compiler actually emitted the dependency stream. Re-run such units.
    return dependencies or None


def tool_identity(tools):
    """Hash executables and adjacent DLLs, including MSVC's actual frontend."""
    files = set()
    for tool in tools:
        if not tool:
            return None
        p = Path(tool).resolve()
        if not p.is_file():
            return None
        files.add(p)
        # Windows cl.exe delegates parsing to c1xx.dll; LLVM may load shared DLLs.
        files.update(p.parent.glob('*.dll'))
        files.update(p.parent.glob('*.cfg'))
    try:
        return digest({canonical(p): file_digest(p) for p in sorted(files)})
    except OSError:
        return None


def project_configs(root, unit):
    """clang-tidy's inherited config may live above the checkout, too."""
    paths = {Path(root) / 'tools' / 'verify.py', Path(__file__),
             Path(root) / '.clang-tidy', Path(root) / '.clang-format'}
    for parent in Path(unit).resolve().parents:
        paths.add(parent / '.clang-tidy')
    return sorted(paths)


class DependencyCache:
    def __init__(self, root, path, *, tools, environment, include_roots,
                 enabled=True, configuration=None):
        self.root = canonical(root)
        self.path = Path(path)
        self.enabled = enabled
        self.started_ns = time.time_ns()
        self.namespace, self.names, self.roots = include_namespace(root, include_roots) if enabled else (None, set(), [])
        tool = tool_identity(tools) if enabled and self.namespace else None
        # Do not expose arbitrary environment values in reports or cache files.
        self.context = digest([SCHEMA, self.root, self.namespace, tool,
                               sorted(environment.items()), platform.platform(), sys.version, configuration]) if tool else None
        self._read = lru_cache(maxsize=None)(self._read_dependency)
        self.entries = {}
        self.fresh = {}
        if self.context:
            try:
                data = json.loads(self.path.read_text(encoding='utf-8'))
                if data.get('schema') == SCHEMA and data.get('context') == self.context:
                    self.entries = data['entries'] if isinstance(data['entries'], dict) else {}
            except (OSError, ValueError, KeyError, TypeError, AttributeError):
                pass

    def key(self, unit, args):
        if not self.context:
            return None
        try:
            configs = {canonical(p): file_digest(p) if p.is_file() else None
                       for p in project_configs(self.root, unit)}
            return digest([canonical(unit), list(map(str, args)), configs])
        except OSError:
            return None

    def _read_dependency(self, name, stat):
        p = Path(name)
        try:
            data = p.read_bytes()
            after = p.stat()
            if stat != after or after.st_mtime_ns > self.started_ns or after.st_ctime_ns > self.started_ns:
                return None
            if VOLATILE.search(data):
                return None
            # Join preprocessor line splices before inspecting optional
            # includes. Guard *all* optional probes, including SDK headers;
            # ordinary system macro includes are resolved by the trace.
            normalized = re.sub(rb'\\\r?\n', b'', data)
            probes = PROBE.findall(normalized)
            invocations = re.findall(rb'\b__(?:has_include(?:_next)?|has_embed)\s*\(', normalized)
            if len(probes) != len(invocations):
                return None
            directives = DIRECTIVE.findall(normalized) if within(name, self.root) else []
            for raw in probes + directives:
                raw = raw.strip()
                match = re.match(rb'[<"]([^>"]+)[>"]', raw)
                if not match:
                    return None
                spelling = os.fsdecode(match[1]).replace('\\', '/')
                if spelling.startswith('/') or re.match(r'^[A-Za-z]:', spelling):
                    return None
                parts = set(Path(spelling).parts)
                if parts & GENERATED:
                    return None
                if '..' in parts:
                    candidate = canonical(p.parent / spelling)
                    if candidate not in self.names:
                        return None
            return hashlib.sha256(data).hexdigest()
        except OSError:
            return None

    def hashes(self, paths):
        out = {}
        for name in sorted(paths):
            if name not in self.names:
                return None
            try:
                value = self._read(name, Path(name).stat())
            except OSError:
                return None
            if value is None:
                return None
            out[name] = value
        return out

    def lookup(self, unit, args):
        key = self.key(unit, args)
        entry = self.entries.get(key) if key else None
        if not isinstance(entry, dict) or not isinstance(entry.get('deps'), dict):
            return None
        if canonical(unit) not in entry['deps'] or not isinstance(entry.get('result'), dict):
            return None
        if self.hashes(entry['deps']) != entry['deps']:
            return None
        result = entry['result']
        if result.get('exit') != 0 or result.get('errors') != 0:
            return None
        self.fresh[key] = entry
        return result

    def remember(self, unit, args, trace, result):
        key = self.key(unit, args)
        if not key or not trace or result.get('exit') != 0 or result.get('errors') != 0:
            return False
        deps = self.hashes(set(trace) | {canonical(unit)})
        if deps is None:
            return False
        self.fresh[key] = {'deps': deps, 'result': result}
        return True

    def save(self):
        if not self.context or not self.enabled:
            return
        # Never publish a hit if a directory member or tracked header changed
        # during the run. A cache write failure affects speed only.
        try:
            if include_namespace(self.root, self.roots)[0] != self.namespace:
                return
            self._read.cache_clear()
            fresh = {key: entry for key, entry in self.fresh.items()
                     if self.hashes(entry['deps']) == entry['deps']}
            atomic_json(self.path, {'schema': SCHEMA, 'context': self.context, 'entries': fresh})
        except OSError:
            pass
