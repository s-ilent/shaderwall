"""Worktree-scoped verification storage and exclusive workspace ownership."""
import contextlib
import hashlib
import json
import os
from pathlib import Path
import tempfile


def workspace_for(root, temp_root=None):
    # Resolve aliases and normalise case on Windows. Separate worktrees may share
    # .git but must never share mutable source copies, reports or local caches.
    identity = os.path.normcase(str(Path(root).resolve()))
    key = hashlib.sha256(os.fsencode(identity)).hexdigest()[:24]
    return Path(temp_root or tempfile.gettempdir()) / ('shaderwall-gate-' + key)


@contextlib.contextmanager
def workspace_lock(workspace):
    """Fail fast if another process owns this workspace; OS releases on crash.

    Do not unlink the lock file: a second process could open a different inode
    while the first still holds a lock. Never clean the workspace root itself.
    """
    workspace = Path(workspace).resolve()
    workspace.mkdir(parents=True, exist_ok=True)
    with (workspace / '.verification.lock').open('a+b') as handle:
        if handle.seek(0, os.SEEK_END) == 0:
            handle.write(b'\0')
            handle.flush()
        handle.seek(0)
        try:
            if os.name == 'nt':
                import msvcrt
                msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise RuntimeError(f'Verification workspace is busy: {workspace}') from exc
        try:
            yield workspace
        finally:
            handle.seek(0)
            if os.name == 'nt':
                msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(handle.fileno(), fcntl.LOCK_UN)


def atomic_json(path, value):
    """Readers never observe a partially written report."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8', dir=path.parent,
                                         prefix='.verify-', delete=False) as handle:
            temporary = Path(handle.name)
            json.dump(value, handle, indent=2)
            handle.write('\n')
        os.replace(temporary, path)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
