"""Content-checked isolated source mirror; caller owns workspace lock.

Only declared source inputs survive. Build products, reports, caches inside the
mirror and stray files never survive. The Zig caches live outside this tree.
"""
from dataclasses import dataclass
import hashlib
import os
from pathlib import Path
import shutil
import tempfile
import time


def hash_file(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def is_link(path):
    info = path.lstat()
    return path.is_symlink() or bool(getattr(info, 'st_file_attributes', 0) & 0x400)


def safe_remove(path):
    if is_link(path):
        # Directory junctions on Windows must be removed without traversal.
        if path.is_dir() and not path.is_symlink():
            path.rmdir()
        else:
            path.unlink()
    elif path.is_dir():
        shutil.rmtree(path)
    else:
        path.unlink()


def reset_tree(build):
    """Clean only this locked workspace's source tree, with bounded retries."""
    build = Path(build)
    for stale in build.parent.glob(build.name + '-stale-*'):
        try: safe_remove(stale)
        except OSError: pass  # a previous child may still hold a handle
    if not (build.exists() or build.is_symlink()):
        return
    if is_link(build):
        safe_remove(build)
        return
    doomed = build.with_name(build.name + '-stale-' + str(os.getpid()))
    try:
        if doomed.exists() or doomed.is_symlink(): safe_remove(doomed)
        build.rename(doomed)
    except OSError:
        for attempt in range(3):
            try:
                if build.exists() or build.is_symlink(): safe_remove(build)
                return
            except OSError:
                if attempt == 2: raise
                time.sleep(0.5 * 2**attempt)
    else:
        try: safe_remove(doomed)
        except OSError: pass  # renamed output is no longer part of the build


@dataclass
class Mirror:
    source: Path
    dest: Path

    def __post_init__(self):
        self.source = Path(self.source).resolve()
        raw = Path(self.dest).absolute()
        if raw.exists() or raw.is_symlink():
            if is_link(raw):
                raise ValueError('Mirror root is a link or reparse point')
        self.dest = raw.resolve()
        if self.dest == self.source or self.dest in self.source.parents or self.source in self.dest.parents:
            raise ValueError('Source and mirror must be disjoint')
        self.dest.mkdir(parents=True, exist_ok=True)
        self.manifest = {}
        self.stats = {'copied': 0, 'reused': 0, 'removed': 0, 'bytes_written': 0, 'bytes_reused': 0}
        self._names = set()

    def add(self, src, rel=None):
        src = Path(src).absolute()
        rel = Path(rel) if rel is not None else src.relative_to(self.source)
        if rel.is_absolute() or rel.drive or not rel.parts or '..' in rel.parts:
            raise ValueError('Unsafe source path: ' + str(rel))
        if src.resolve() != src or self.source not in src.parents or not src.is_file() or is_link(src):
            raise ValueError('Non-regular or redirected source: ' + str(src))
        name = rel.as_posix()
        folded = os.path.normcase(str(rel))
        if folded in self._names:
            raise ValueError('Duplicate source path: ' + name)
        self._names.add(folded)
        dest = self.dest / rel
        # Refuse to follow stale junctions/symlinks even in ancestor folders.
        parent = self.dest
        for part in rel.parts[:-1]:
            parent /= part
            if parent.exists() or parent.is_symlink():
                if is_link(parent) or not parent.is_dir():
                    safe_remove(parent)
            parent.mkdir(exist_ok=True)
        before = hash_file(src)
        size = src.stat().st_size
        if dest.exists() or dest.is_symlink():
            if is_link(dest) or not dest.is_file():
                safe_remove(dest)
            elif hash_file(dest) == before:
                self.manifest[name] = before
                self.stats['reused'] += 1
                self.stats['bytes_reused'] += size
                return before
        # Do not preserve an edited source's original mtime: a same-size edit
        # with its timestamp restored must still invalidate compiler metadata.
        # Replacement also ensures a distinct inode/file identity on NTFS.
        old_mtime = dest.stat().st_mtime_ns if dest.exists() else None
        temp = None
        try:
            with tempfile.NamedTemporaryFile(dir=dest.parent, prefix='.mirror-', delete=False) as f:
                temp = Path(f.name)
                with src.open('rb') as stream:
                    shutil.copyfileobj(stream, f)
            if hash_file(temp) != before or hash_file(src) != before:
                raise RuntimeError('Source changed while copying: ' + str(src))
            if old_mtime is not None and temp.stat().st_mtime_ns == old_mtime:
                now = max(time.time_ns(), old_mtime + 1_000_000_000)
                os.utime(temp, ns=(now, now))
            os.replace(temp, dest)
        finally:
            if temp is not None:
                temp.unlink(missing_ok=True)
        self.manifest[name] = before
        self.stats['copied'] += 1
        self.stats['bytes_written'] += size
        return before

    def finish(self):
        # Traverse top down without following links. Delete entire undeclared
        # directories (e.g. build, __pycache__) rather than retaining old exe's.
        wanted_dirs = {p.as_posix() for name in self.manifest for p in Path(name).parents if p != Path('.')}
        def prune(folder):
            for path in folder.iterdir():
                name = path.relative_to(self.dest).as_posix()
                if name in self.manifest:
                    if is_link(path) or not path.is_file() or hash_file(path) != self.manifest[name]:
                        raise RuntimeError('Mirror input changed: ' + name)
                elif name in wanted_dirs and not is_link(path) and path.is_dir():
                    prune(path)
                else:
                    safe_remove(path)
                    self.stats['removed'] += 1
        prune(self.dest)
        for name, digest in self.manifest.items():
            if not (self.dest / name).is_file():
                raise RuntimeError('Missing mirrored input: ' + name)
        return dict(self.stats)


def stamp_copied_input(path, digest, previous):
    """Preserve staging timestamp only when its previously recorded bytes match.

    A same-size source edit with a restored timestamp must invalidate a Zig
    cache entry even on the ordinary clean-copy path. This is not a compiler
    result cache; it is an input identity record. Unknown provenance gets a
    fresh timestamp. Store the filesystem's actual (possibly rounded) value.
    """
    old = previous if isinstance(previous, dict) else {}
    old_stamp = old.get('mtime_ns')
    if not isinstance(old_stamp, int) or old_stamp < 0:
        old_stamp = 0
    if old.get('sha256') == digest and old_stamp:
        stamp = old_stamp
    else:
        stamp = max(time.time_ns(), old_stamp + 1_000_000_000)
    info = path.stat()
    os.utime(path, ns=(info.st_atime_ns, stamp))
    actual = path.stat().st_mtime_ns
    if old.get('sha256') != digest and actual == old_stamp:
        raise RuntimeError('Cannot invalidate staged source timestamp: ' + str(path))
    return {'sha256': digest, 'mtime_ns': actual}
