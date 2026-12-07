"""Fixture hygiene for the localisation catalogues.

Drift between a .po source and its committed .mo is caught by
tools/locale_fixtures.py, which needs GNU gettext. These checks run everywhere.
"""
import re
import unittest
from pathlib import Path

import locale_fixtures as lf

TAG = re.compile(r'^[a-z]{2,3}(-[A-Z][a-z]{3})?(-([A-Z]{2}|[0-9]{3}))?$')


class LocalisationFixtureTests(unittest.TestCase):
    def test_every_source_has_a_compiled_catalogue(self):
        sources = lf.catalogues()
        self.assertTrue(sources, 'no catalogue fixtures found')
        for po in sources:
            with self.subTest(po=po.name):
                self.assertTrue((po.parent / (po.stem + '.mo')).is_file())

    def test_fixture_names_are_valid_tags(self):
        # The runtime builds a filename from the manifest entry, so a fixture with
        # a stem the adapter would reject could never be loaded.
        for po in lf.catalogues():
            with self.subTest(po=po.name):
                self.assertRegex(po.stem, TAG)

    def test_fixtures_are_not_product_translations(self):
        # Product catalogues belong in locales/ and are validated at release. The
        # fixtures exist to exercise the runtime and must never be shipped.
        product = lf.ROOT / 'locales'
        shipped = sorted(p.name for p in product.glob('*.mo')) if product.is_dir() else []
        self.assertEqual(shipped, [], 'product catalogues are not part of this pass')
        self.assertTrue(any(p.suffix == '.po' for p in lf.FIXTURES.iterdir()))


if __name__ == '__main__':
    unittest.main()
