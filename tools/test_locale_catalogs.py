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


class CatalogueSourceTests(unittest.TestCase):
    """A source must be canonical: no locations, sorted, unique, real metadata."""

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

    def header(self, date=''):
        return lc.pot_header(date).encode() + b'\n\n'

    def run_verify(self):
        import sys
        argv = sys.argv
        # This root has no sources, so the template drift check must skip.
        sys.argv = ['locale_catalogs.py', 'verify', '--xgettext', 'definitely-not-xgettext']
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

    def test_canonical_template_passes(self):
        self.write('shaderwall.pot', self.header() + b'msgid "A"\nmsgstr ""\n\nmsgid "B"\nmsgstr ""\n')
        self.assertEqual(self.run_verify(), 0)

    def test_template_location_fails(self):
        self.write('shaderwall.pot', self.header() + b'#: src/a.cpp:3\nmsgid "A"\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_catalogue_location_fails(self):
        self.write('de.po', b'#: src/a.cpp:3\nmsgid "A"\nmsgstr "A"\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_unsorted_messages_fail(self):
        self.write('shaderwall.pot', self.header() + b'msgid "B"\nmsgstr ""\n\nmsgid "A"\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_duplicate_messages_fail(self):
        self.write('shaderwall.pot', self.header() + b'msgid "A"\nmsgstr ""\n\nmsgid "A"\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_placeholder_header_fails(self):
        self.write('shaderwall.pot', b'# SOME DESCRIPTIVE TITLE.\n#, fuzzy\nmsgid ""\nmsgstr ""\n'
                                     b'"Project-Id-Version: ShaderWall\\n"\n\nmsgid "A"\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_fragment_message_fails(self):
        self.write('shaderwall.pot', self.header() + b'msgid "Added "\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_plural_fragment_fails(self):
        self.write('shaderwall.pot', self.header() + b'msgid "One file"\nmsgid_plural " files"\n'
                                                    b'msgstr[0] ""\nmsgstr[1] ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_marketing_wording_fails(self):
        self.write('shaderwall.pot', self.header() + b'msgid "Supercharge your workflow"\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_emoji_fails(self):
        self.write('shaderwall.pot', self.header() + 'msgid "Ready \U0001F680"\nmsgstr ""\n'.encode())
        self.assertNotEqual(self.run_verify(), 0)

    def test_id_without_english_reference_fails(self):
        self.write('shaderwall.pot', self.header() + b'msgid "library.import"\nmsgstr ""\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_id_with_english_reference_passes(self):
        self.write('shaderwall.pot', self.header() + b'#. English: Import...\nmsgid "library.import"\nmsgstr ""\n')
        self.assertEqual(self.run_verify(), 0)

    def test_placeholder_mismatch_fails(self):
        self.write('shaderwall.pot', self.header() + b'#. English: {} of {}\nmsgid "progress.count"\nmsgstr "{} sur"\n')
        self.assertNotEqual(self.run_verify(), 0)

    def test_matching_placeholders_pass(self):
        self.write('shaderwall.pot', self.header() + b'#. English: {} of {}\nmsgid "progress.count"\nmsgstr "{} sur {}"\n')
        self.assertEqual(self.run_verify(), 0)

    def test_linguas_limits_the_shipped_catalogues(self):
        folder = self.root / 'locales'
        (folder / 'LINGUAS').write_text('de\n# fr is not ready\n', encoding='utf-8')
        (folder / 'de.po').write_text('', encoding='utf-8')
        (folder / 'fr.po').write_text('', encoding='utf-8')
        self.assertEqual([po.name for po in lc.catalogues(self.root / 'locales')], ['de.po'])

    def test_without_linguas_every_catalogue_is_shipped(self):
        folder = self.root / 'locales'
        (folder / 'de.po').write_text('', encoding='utf-8')
        (folder / 'fr.po').write_text('', encoding='utf-8')
        self.assertEqual([po.name for po in lc.catalogues(folder)], ['de.po', 'fr.po'])

    def test_compare_template_reports_stale_and_missing(self):
        committed = self.write('committed.pot', self.header() + b'msgid "A"\nmsgstr ""\n')
        fresh = self.write('fresh.pot', self.header() + b'msgid "B"\nmsgstr ""\n')
        self.assertEqual(len(lc.compare_template(committed, fresh)), 2)

    def test_compare_template_ignores_the_header_date(self):
        committed = self.write('committed.pot', self.header('2026-01-01 00:00+0000') + b'msgid "A"\nmsgstr ""\n')
        fresh = self.write('fresh.pot', self.header('2026-12-09 12:00+1030') + b'msgid "A"\nmsgstr ""\n')
        self.assertEqual(lc.compare_template(committed, fresh), [])

    def test_normalise_pot_sorts_dedupes_and_is_idempotent(self):
        path = self.write('shaderwall.pot', b'#: src/a.cpp:1\nmsgid "B"\nmsgstr ""\n\n'
                                             b'#: src/a.cpp:2\nmsgid "A"\nmsgstr ""\n\n'
                                             b'#: src/a.cpp:3\nmsgid "A"\nmsgstr ""\n')
        lc.normalise_pot(path)
        first = path.read_bytes()
        lc.normalise_pot(path)
        self.assertEqual(first, path.read_bytes())
        self.assertLess(first.index(b'msgid "A"'), first.index(b'msgid "B"'))
        self.assertEqual(first.count(b'msgid "A"'), 1)
        self.assertNotIn(b'#:', first)
        self.assertEqual(self.run_verify(), 0)

    def test_normalise_po_keeps_obsolete_entries_last(self):
        path = self.write('de.po', b'msgid "B"\nmsgstr "B"\n\nmsgid "A"\nmsgstr "A"\n\n'
                                   b'#~ msgid "Gone"\n#~ msgstr "Weg"\n')
        lc.normalise_po(path)
        text = path.read_bytes()
        self.assertLess(text.index(b'msgid "A"'), text.index(b'msgid "B"'))
        self.assertLess(text.index(b'msgid "B"'), text.index(b'#~ msgid "Gone"'))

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


class EnglishReferenceTests(unittest.TestCase):
    """An ID-keyed entry is unreadable to a translator without its English."""

    def setUp(self):
        self.original = lc.ROOT
        self.temp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.temp.name)
        (self.root / 'src').mkdir()
        (self.root / 'locales').mkdir()
        lc.ROOT = self.root

    def tearDown(self):
        self.temp.cleanup()
        lc.ROOT = self.original

    def source(self, text, name='a.cpp'):
        (self.root / 'src' / name).write_text(text, encoding='utf-8', newline='')

    def template(self, text):
        path = self.root / 'locales' / 'shaderwall.pot'
        path.write_text(text, encoding='utf-8', newline='')
        return path

    def test_references_are_read_from_the_sources(self):
        self.source('const char* x = tri("log.copied", "Log copied.");\n')
        self.assertEqual(lc.english_references(self.root / 'src'), {'log.copied': 'Log copied.'})

    def test_conflicting_english_for_one_id_is_rejected(self):
        self.source('tri("log.copied", "Log copied.");\n', name='a.cpp')
        self.source('tri("log.copied", "Copied.");\n', name='b.cpp')
        with self.assertRaises(SystemExit):
            lc.english_references(self.root / 'src')

    def test_annotate_adds_the_english_comment(self):
        self.source('tri("log.copied", "Log copied.");\n')
        path = self.template('msgid ""\nmsgstr ""\n\nmsgid "log.copied"\nmsgstr ""\n')
        lc.annotate_english(path, self.root / 'src')
        self.assertIn(b'#. English: Log copied.\nmsgid "log.copied"', path.read_bytes())

    def test_annotate_rejects_an_id_with_no_entry(self):
        self.source('tri("log.copied", "Log copied.");\n')
        path = self.template('msgid ""\nmsgstr ""\n\nmsgid "other"\nmsgstr ""\n')
        with self.assertRaises(SystemExit):
            lc.annotate_english(path, self.root / 'src')


class PlaceholderTests(unittest.TestCase):
    """An ID key has no placeholders, so the English reference is the contract."""

    def test_matching_placeholders_pass(self):
        self.assertEqual(lc.format_problems('{} of {}', '{} sur {}'), [])

    def test_dropped_placeholder_fails(self):
        self.assertTrue(lc.format_problems('{} of {}', '{} sur'))

    def test_reordered_arguments_are_allowed(self):
        # std::format translations may reorder arguments for grammar.
        self.assertEqual(lc.format_problems('{0} of {1}', '{1} sur {0}'), [])

    def test_a_renamed_argument_fails(self):
        self.assertTrue(lc.format_problems('{0} of {1}', '{0} sur {2}'))

    def test_plain_text_has_no_contract(self):
        self.assertEqual(lc.format_problems('Wallpapers', 'Fondos'), [])

    def test_translations_reads_every_plural_form(self):
        block = b'msgid "x"\nmsgid_plural "xs"\nmsgstr[0] "one"\nmsgstr[1] "many"\n'
        self.assertEqual(lc.translations(block), {0: 'one', 1: 'many'})


class HeaderTests(unittest.TestCase):
    """A catalogue header the runtime cannot trust is a broken language."""

    GOOD = ('msgid ""\nmsgstr ""\n"Language: de\\n"\n"MIME-Version: 1.0\\n"\n'
            '"Content-Type: text/plain; charset=UTF-8\\n"\n'
            '"Content-Transfer-Encoding: 8bit\\n"\n'
            '"Plural-Forms: nplurals=2; plural=(n != 1);\\n"\n')

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def catalogue(self, text, name='de.po'):
        path = self.root / name
        path.write_text(text, encoding='utf-8', newline='')
        return path

    def test_a_complete_header_passes(self):
        self.assertEqual(lc.header_problems(self.catalogue(self.GOOD)), [])

    def test_a_missing_plural_form_fails(self):
        path = self.catalogue(self.GOOD.replace('"Plural-Forms: nplurals=2; plural=(n != 1);\\n"\n', ''))
        self.assertTrue(any('Plural-Forms' in problem for problem in lc.header_problems(path)))

    def test_a_language_mismatch_fails(self):
        path = self.catalogue(self.GOOD, name='fr.po')
        self.assertTrue(any('Language' in problem for problem in lc.header_problems(path)))

    def test_a_non_utf8_charset_fails(self):
        path = self.catalogue(self.GOOD.replace('charset=UTF-8', 'charset=ISO-8859-1'))
        self.assertTrue(any('UTF-8' in problem for problem in lc.header_problems(path)))


if __name__ == '__main__':
    unittest.main()
