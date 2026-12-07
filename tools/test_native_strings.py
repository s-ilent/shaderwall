"""The native string table and the catalogues must agree.

Translated native text comes from the same .po files as the ImGui layer, so a
msgid that exists only in src/native_strings.h would never be translated and a
translation for a language with no LANGUAGE mapping would silently be dropped.
"""
import re
import unittest
from pathlib import Path

import native_strings as ns

ROOT = Path(__file__).resolve().parents[1]
POT = ROOT / 'locales' / 'shaderwall.pot'
MSGID = re.compile(r'^msgid "((?:[^"\\]|\\.)*)"$', re.M)


class NativeStringTests(unittest.TestCase):
    def rows(self):
        return ns.read_rows(ROOT / 'src' / 'native_strings.h')

    def test_ids_are_unique_and_in_range(self):
        rows = self.rows()
        self.assertTrue(rows)
        ids = [number for _, number, _ in rows]
        self.assertEqual(len(ids), len(set(ids)))
        for number in ids:
            self.assertGreaterEqual(number, 1)
            self.assertLessEqual(number, 0xFFFF)

    def test_every_native_string_is_in_the_catalogue(self):
        # Otherwise a translator can never see it and the surface stays English.
        self.assertTrue(POT.is_file(), 'run python tools/locale_catalogs.py extract')
        catalogued = {ns.unescape(m) for m in MSGID.findall(POT.read_text(encoding='utf-8'))}
        missing = [english for _, _, english in self.rows() if english not in catalogued]
        self.assertEqual(missing, [], 'native strings missing from the POT: ' + '; '.join(missing[:5]))

    def test_every_translation_has_a_language_mapping(self):
        folder = ROOT / 'locales'
        if not folder.is_dir():
            self.skipTest('no locales folder')
        for po in sorted(folder.glob('*.po')):
            with self.subTest(po=po.name):
                self.assertIn(po.stem, ns.LANGUAGES, 'no LANGUAGE mapping for ' + po.stem)


if __name__ == '__main__':
    unittest.main()
