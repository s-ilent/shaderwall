"""Portable concurrency and reporting regressions."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from verify_workspace import atomic_json, workspace_for, workspace_lock


class WorkspaceTests(unittest.TestCase):
    def test_worktrees_and_aliases(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            a, b = root / 'a', root / 'b'
            a.mkdir(); b.mkdir()
            self.assertEqual(workspace_for(a, root), workspace_for(a / '..' / 'a', root))
            self.assertNotEqual(workspace_for(a, root), workspace_for(b, root))

    def child(self, workspace):
        return subprocess.run([sys.executable, '-c',
            'from verify_workspace import workspace_lock\n'
            'import sys\n'
            'with workspace_lock(sys.argv[1]): print("owned")', str(workspace)],
            cwd=Path(__file__).resolve().parent, capture_output=True, text=True, timeout=10)

    def test_cross_process_exclusion_and_release(self):
        with tempfile.TemporaryDirectory() as tmp:
            a, b = Path(tmp) / 'a', Path(tmp) / 'b'
            with workspace_lock(a):
                blocked = self.child(a)
                self.assertNotEqual(blocked.returncode, 0)
                self.assertIn('workspace is busy', blocked.stderr)
                self.assertEqual(self.child(b).returncode, 0)
            self.assertEqual(self.child(a).returncode, 0)

    def test_crash_releases_lock(self):
        with tempfile.TemporaryDirectory() as tmp:
            result = subprocess.run([sys.executable, '-c',
                'from verify_workspace import workspace_lock\n'
                'import sys, os\n'
                'with workspace_lock(sys.argv[1]): os._exit(42)', tmp],
                cwd=Path(__file__).resolve().parent, timeout=10)
            self.assertEqual(result.returncode, 42)
            self.assertEqual(self.child(tmp).returncode, 0)

    def test_reports_replace_atomically(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'reports' / 'result.json'
            atomic_json(path, {'status': 'pass'})
            atomic_json(path, {'status': 'fail', 'seconds': 1.2})
            self.assertEqual(json.loads(path.read_text()), {'status': 'fail', 'seconds': 1.2})
            self.assertEqual(list(path.parent.iterdir()), [path])


if __name__ == '__main__':
    unittest.main()
