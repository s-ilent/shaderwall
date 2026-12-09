"""The audit is a ratchet: known literals stay, a new one fails the gate."""
import contextlib
import io
import pathlib
import tempfile
import unittest

import locale_audit as la


class AuditTests(unittest.TestCase):
    def setUp(self):
        self.original = la.ROOT
        self.temp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.temp.name)
        (self.root / 'src').mkdir()
        la.ROOT = self.root

    def tearDown(self):
        self.temp.cleanup()
        la.ROOT = self.original

    def source(self, text, name='a.cpp'):
        path = self.root / 'src' / name
        path.write_text(text, encoding='utf-8', newline='')
        return path

    def baseline(self, text, name='baseline.txt'):
        path = self.root / name
        path.write_text(text, encoding='utf-8', newline='')
        return path

    def run_check(self, baseline):
        import sys
        argv = sys.argv
        sys.argv = ['locale_audit.py', '--check', str(baseline)]
        try:
            with contextlib.redirect_stderr(io.StringIO()) as errors, contextlib.redirect_stdout(io.StringIO()):
                result = la.main()
            return result, errors.getvalue()
        finally:
            sys.argv = argv

    def test_unwrapped_display_text_is_found(self):
        self.source('ImGui::TextUnformatted("Hello");\n')
        self.assertEqual(la.scan(), [('src/a.cpp', 'Hello')])

    def test_localised_text_is_ignored(self):
        self.source('ImGui::TextUnformatted(tr("Hello"));\n')
        self.assertEqual(la.scan(), [])

    def test_identity_and_format_are_ignored(self):
        self.source('ImGui::BeginCombo("##id", preview);\nImGui::Text("%.2f s", value);\n')
        self.assertEqual(la.scan(), [])

    def test_marker_ignores_the_line(self):
        self.source('ImGui::TextDisabled("dot"); // locale-audit: ignore separator\n')
        self.assertEqual(la.scan(), [])

    def test_matching_baseline_passes(self):
        self.source('ImGui::TextUnformatted("Hello");\n')
        result, _ = self.run_check(self.baseline('src/a.cpp|Hello\n'))
        self.assertEqual(result, 0)

    def test_new_literal_fails(self):
        self.source('ImGui::TextUnformatted("Hello");\n')
        result, errors = self.run_check(self.baseline('# empty\n'))
        self.assertEqual(result, 1)
        self.assertIn('Hello', errors)

    def test_stale_entry_is_a_note_not_a_failure(self):
        self.source('ImGui::TextUnformatted("Hello");\n')
        result, _ = self.run_check(self.baseline('src/a.cpp|Hello\nsrc/a.cpp|Gone\n'))
        self.assertEqual(result, 0)


if __name__ == '__main__':
    unittest.main()
