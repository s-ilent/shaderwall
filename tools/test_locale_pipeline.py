"""The whole catalogue pipeline, run with the real GNU gettext tools.

extract, merge, verify and compile on a throwaway tree, including the
placeholder gate rejecting a bad translation. Skipped when gettext is not
installed, because a machine without the tools proves nothing about it.
"""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
HAVE_GETTEXT = all(shutil.which(name) for name in ('xgettext', 'msgmerge', 'msgfmt'))

NATIVE_HEADER = '#pragma once\n#define SW_NATIVE_STRINGS(X) X(IDS_TRAY_TOOLTIP, 4001, "tray.tooltip", "ShaderWall")\n'
SAMPLE = '''const char* hello() { return tri("sample.hello", "Hello"); }
const char* count(int n) { return nformat(n, "sample.count", "{} file", "{} files", n); }
'''
GERMAN_HEADER = '''msgid ""
msgstr ""
"Project-Id-Version: ShaderWall test\\n"
"Language: de\\n"
"MIME-Version: 1.0\\n"
"Content-Type: text/plain; charset=UTF-8\\n"
"Content-Transfer-Encoding: 8bit\\n"
"Plural-Forms: nplurals=2; plural=(n != 1);\\n"

'''


@unittest.skipUnless(HAVE_GETTEXT, 'GNU gettext is not installed')
class PipelineTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        (self.root / 'src').mkdir()
        (self.root / 'tools').mkdir()
        for name in ('locale_catalogs.py', 'native_strings.py'):
            shutil.copy(TOOLS / name, self.root / 'tools' / name)
        (self.root / 'src' / 'native_strings.h').write_text(NATIVE_HEADER, encoding='utf-8', newline='')
        (self.root / 'src' / 'sample.cpp').write_text(SAMPLE, encoding='utf-8', newline='')

    def tearDown(self):
        self.temp.cleanup()

    def run_tool(self, *args):
        return subprocess.run([sys.executable, str(self.root / 'tools' / 'locale_catalogs.py'), *args],
                              cwd=self.root, capture_output=True, text=True)

    def catalogue(self, text):
        path = self.root / 'locales' / 'de.po'
        path.write_text(GERMAN_HEADER + text, encoding='utf-8', newline='')
        return path

    def translate(self, *pairs):
        """Edit the merged catalogue, keeping its comments and order."""
        path = self.root / 'locales' / 'de.po'
        text = path.read_text(encoding='utf-8')
        for old, new in pairs:
            if old not in text:
                raise AssertionError(f'not in the merged catalogue: {old!r}')
            text = text.replace(old, new)
        path.write_text(text, encoding='utf-8', newline='')

    def test_extract_merge_verify_compile(self):
        result = self.run_tool('extract')
        self.assertEqual(result.returncode, 0, result.stderr)
        pot = (self.root / 'locales' / 'shaderwall.pot').read_text(encoding='utf-8')
        self.assertIn('msgid "sample.hello"', pot)
        self.assertIn('#. English: Hello', pot)

        self.catalogue('')
        result = self.run_tool('merge')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.translate(
            ('msgid "sample.hello"\nmsgstr ""', 'msgid "sample.hello"\nmsgstr "Hallo"'),
            ('msgid "sample.count"\nmsgid_plural "{} files"\nmsgstr[0] ""\nmsgstr[1] ""',
             'msgid "sample.count"\nmsgid_plural "{} files"\nmsgstr[0] "{} Datei"\nmsgstr[1] "{} Dateien"'))

        result = self.run_tool('verify')
        self.assertEqual(result.returncode, 0, result.stderr)

        out = self.root / 'build' / 'locales'
        result = self.run_tool('compile', '--out', str(out))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue((out / 'de.mo').is_file())

    def test_a_broken_placeholder_is_rejected(self):
        self.assertEqual(self.run_tool('extract').returncode, 0)
        self.catalogue('')
        self.assertEqual(self.run_tool('merge').returncode, 0)
        self.translate(
            ('msgid "sample.hello"\nmsgstr ""', 'msgid "sample.hello"\nmsgstr "Hallo"'),
            ('msgid "sample.count"\nmsgid_plural "{} files"\nmsgstr[0] ""\nmsgstr[1] ""',
             'msgid "sample.count"\nmsgid_plural "{} files"\nmsgstr[0] "Datei"\nmsgstr[1] "{} Dateien"'))
        result = self.run_tool('verify')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('placeholder', result.stderr)


if __name__ == '__main__':
    unittest.main()
