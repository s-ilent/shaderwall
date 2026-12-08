"""The native string table and the catalogues must agree.

Translated native text comes from the same .po files as the ImGui layer, so a
msgid that exists only in src/native_strings.h would never be translated and a
translation for a language with no LANGUAGE mapping would silently be dropped.
"""
import re
import shutil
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

    def test_tag_to_langid_matches_windows(self):
        # The generator compiles each tag to a LANGUAGE pair and the runtime maps the
        # same tag back through LocaleNameToLCID. If the two ever disagree a language
        # silently falls back to English, so the table is checked against Windows.
        import ctypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.LocaleNameToLCID.argtypes = [ctypes.c_wchar_p, ctypes.c_ulong]
        kernel.LocaleNameToLCID.restype = ctypes.c_ulong
        for tag, expected in ns.LANGUAGES.items():
            actual = kernel.LocaleNameToLCID(tag, 0) & 0xFFFF
            with self.subTest(tag=tag):
                # Windows must be able to reach the catalogue from the tag itself.
                self.assertIn(actual, expected,
                              f'{tag}: Windows says 0x{actual:04X}, generator has '
                              + ', '.join(f'0x{n:04X}' for n in expected))

    def test_langids_are_distinct(self):
        seen = {}
        for tag, lcids in ns.LANGUAGES.items():
            for lcid in lcids:
                with self.subTest(tag=tag, lcid=f'0x{lcid:04X}'):
                    self.assertNotIn(lcid, seen, f'{tag} collides with {seen.get(lcid)}')
                    seen[lcid] = tag

    @unittest.skipUnless(shutil.which('msgfmt'), 'msgfmt is not installed, so no catalogue can be compiled')
    def test_translated_ampersand_survives_generation(self):
        # A native menu label may carry a mnemonic. The generator must not strip or
        # double it, because Win32 is what interprets it.
        import tempfile
        rows = self.rows()
        _, number, english = rows[4]
        with tempfile.TemporaryDirectory(prefix='sw-native-amp-') as temp:
            folder = Path(temp) / 'locales'
            folder.mkdir()
            (folder / 'de.po').write_text(
                'msgid ""\n'
                'msgstr ""\n'
                '"Language: de\\n"\n'
                '"MIME-Version: 1.0\\n"\n'
                '"Content-Type: text/plain; charset=UTF-8\\n"\n'
                '"Content-Transfer-Encoding: 8bit\\n"\n'
                '\n'
                f'msgid "{english}"\n'
                'msgstr "&Einstellungen..."\n',
                encoding='utf-8')
            out = Path(temp) / 'native.rc'
            proc = __import__('subprocess').run(
                [__import__('sys').executable, str(ROOT / 'tools' / 'native_strings.py'),
                 '--mode', 'rc', '--catalogues', str(folder), '--out', str(out)],
                capture_output=True, text=True)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            text = out.read_text(encoding='utf-8')
            self.assertIn(f'{number}, "&Einstellungen..."', text)

    def test_screensaver_dialog_template_is_shared(self):
        # One template serves every language: text is set at run time by control id,
        # so a new template per language would be a silent layout fork.
        rc = (ROOT / 'src' / 'saver.rc').read_text(encoding='utf-8')
        self.assertEqual(rc.count('DIALOGEX'), 1)
        for control in ('IDC_SHADER_LABEL', 'IDC_SHADER', 'IDC_BROWSE_SHADER', 'IDC_ENABLE_HDR',
                        'IDC_PACKED_HDR', 'IDC_FPS_LABEL', 'IDC_FPS', 'IDC_SCALE_LABEL', 'IDC_SCALE',
                        'IDC_NOTE', 'IDC_RESET', 'IDOK', 'IDCANCEL'):
            with self.subTest(control=control):
                self.assertIn(control, rc)
        self.assertNotIn('LANGUAGE', rc, 'the template stays one layout, language lives in the string table')


if __name__ == '__main__':
    unittest.main()
