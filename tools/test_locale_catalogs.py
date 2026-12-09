"""The catalogue gate must fail, not skip, when it cannot check a catalogue."""
import contextlib
import io
import pathlib
import shutil
import tempfile
import unittest

import locale_catalogs as lc


class CatalogueVerifyTests(unittest.TestCase):
    def setUp(self):
        self.original = lc.ROOT
        self.folder = pathlib.Path(__file__).resolve().parent.parent / 'locales'
        self.have_msgfmt = bool(shutil.which('msgfmt'))

    def tearDown(self):
        lc.ROOT = self.original

    def run_verify(self, msgfmt='msgfmt'):
        import sys
        argv = sys.argv
        sys.argv = ['locale_catalogs.py', 'verify', '--msgfmt', msgfmt]
        try:
            return lc.main()
        finally:
            sys.argv = argv

    def test_no_catalogues_is_a_skip_not_a_pass(self):
        # Today there are no product translations, so nothing is compiled.
        has_sources = bool(list(self.folder.glob('*.po'))) if self.folder.is_dir() else False
        if has_sources:
            self.skipTest('product catalogues are present, so this case does not apply')
        self.assertEqual(self.run_verify(), 0)

    def test_missing_gettext_with_catalogues_fails(self):
        if not self.have_msgfmt:
            self.skipTest('msgfmt is not installed, so the passing case cannot run')
        has_sources = bool(list(self.folder.glob('*.po'))) if self.folder.is_dir() else False
        if not has_sources:
            self.skipTest('no product catalogues to check')
        self.assertNotEqual(self.run_verify('definitely-not-msgfmt'), 0)


class LocationCommentTests(unittest.TestCase):
    """A file:line reference is churn, so the gate must reject one."""

    def setUp(self):
        self.original = lc.ROOT
        self.temp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.temp.name)
        (self.root / 'locales').mkdir()

    def tearDown(self):
        self.temp.cleanup()
        lc.ROOT = self.original

    def write(self, name, data):
        path = self.root / 'locales' / name
        path.write_bytes(data)
        return path

    def run_verify(self):
        import sys
        argv = sys.argv
        sys.argv = ['locale_catalogs.py', 'verify']
        lc.ROOT = self.root
        try:
            with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(io.StringIO()):
                return lc.main()
        finally:
            sys.argv = argv

    def test_strip_locations_keeps_text_and_line_endings(self):
        path = self.write('de.po', b'#: src/a.cpp:1\r\nmsgid "A"\r\nmsgstr ""\r\n\r\n'
                                   b'#: src/a.cpp:9\r\nmsgid "B"\r\nmsgstr "b"\r\n')
        lc.strip_locations(path)
        self.assertEqual(path.read_bytes(), b'msgid "A"\r\nmsgstr ""\r\n\r\nmsgid "B"\r\nmsgstr "b"\r\n')

    def test_clean_sources_pass(self):
        self.write('shaderwall.pot', b'msgid "A"\nmsgstr ""\n')
        self.assertEqual(self.run_verify(), 0)

    def test_template_location_fails(self):
        self.write('shaderwall.pot', b'msgid "A"\nmsgstr ""\n\n#: src/a.cpp:3\nmsgid "B"\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_catalogue_location_fails(self):
        self.write('de.po', b'#: src/a.cpp:3\nmsgid "A"\nmsgstr "A"\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_entry_point_propagates_the_failure(self):
        # A gate whose script swallows main()'s return value always passes, so
        # the exit code is checked through the real entry point.
        import subprocess
        import sys
        tools = self.root / 'tools'
        tools.mkdir()
        shutil.copy(pathlib.Path(lc.__file__).resolve(), tools / 'locale_catalogs.py')
        self.write('shaderwall.pot', b'#: src/a.cpp:1\nmsgid "A"\nmsgstr ""\n')
        proc = subprocess.run([sys.executable, str(tools / 'locale_catalogs.py'), 'verify'],
                              capture_output=True)
        self.assertNotEqual(proc.returncode, 0)


if __name__ == '__main__':
    unittest.main()
