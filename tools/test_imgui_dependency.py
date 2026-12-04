import json
from pathlib import Path
import tempfile
import unittest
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
