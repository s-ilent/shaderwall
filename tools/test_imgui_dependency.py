import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import contextlib
import io
import shutil
import subprocess
import imgui_dependency as d

class DependencyTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.path = Path(self.tmp.name)
        for name in d.FILES:
            p = self.path / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text('#define IMGUI_VERSION "1.92.5"\n' if name == 'imgui.h' else 'synthetic test fixture', encoding='utf-8')
        (self.path / 'manifest.json').write_text(json.dumps(d.manifest(self.path)), encoding='utf-8')
    def test_verified(self):
        self.assertEqual(d.verify(self.path)['commit'], d.COMMIT)
    def test_tampered_source(self):
        (self.path / 'imgui.cpp').write_text('changed')
        with self.assertRaises(ValueError): d.verify(self.path)
    def test_missing_notice(self):
        (self.path / 'LICENSE.txt').unlink()
        with self.assertRaises(ValueError): d.verify(self.path)
    def test_version(self):
        (self.path / 'imgui.h').write_text('#define IMGUI_VERSION "wrong"')
        (self.path / 'manifest.json').write_text(json.dumps(d.manifest(self.path)))
        with self.assertRaises(ValueError): d.verify(self.path)

    def test_fetch_existing_verified_once(self):
        with patch.object(d, 'verify', wraps=d.verify) as verify, patch('sys.argv', ['imgui_dependency.py', 'fetch', '--path', str(self.path)]), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(d.main(), 0)
            verify.assert_called_once_with(self.path)

    @unittest.skipUnless(shutil.which('git'), 'Git not installed')
    def test_fetch_pinned_blobs_without_checkout(self):
        def git(*args):
            return subprocess.check_output(['git', '-C', str(self.path), *args], stderr=subprocess.STDOUT).decode().strip()
        git('init')
        git('config', 'core.autocrlf', 'false')
        git('add', '.')
        git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', '-c', 'commit.gpgsign=false', 'commit', '-m', 'fixture')
        commit = git('rev-parse', 'HEAD')
        target = self.path / 'fetched'
        with patch.object(d, 'URL', self.path.as_uri()), patch.object(d, 'COMMIT', commit), patch.object(d, 'verify', wraps=d.verify) as verify:
            recorded = d.fetch(target)
            verify.assert_called_once()
            self.assertEqual(recorded, d.verify(target))
        for name in d.FILES:
            self.assertEqual((target / name).read_bytes(), (self.path / name).read_bytes())
