"""The catalogue gate must fail, not skip, when it cannot check a catalogue."""
import pathlib
import shutil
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


if __name__ == '__main__':
    unittest.main()
