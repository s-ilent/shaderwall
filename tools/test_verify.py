"""Regression tests for verification reporting; no native tools are launched."""
import contextlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import verify as v


def completed(code=0, stdout='', stderr=''):
    return subprocess.CompletedProcess([], code, stdout, stderr)


class VerificationTests(unittest.TestCase):
    def setUp(self):
        v.results.clear()
        self.addCleanup(v.results.clear)
        self.output = io.StringIO()
        self.enterContext(contextlib.redirect_stdout(self.output))

    def test_git_error_is_failure(self):
        with patch.object(v, 'run', return_value=completed(128, stderr='not a repository')):
            self.assertFalse(v.git_hygiene())
        self.assertEqual(v.results[-1]['status'], 'FAIL')
        self.assertIn('not a repository', v.results[-1]['detail'])

    def test_tracked_artifact_inside_excluded_directory(self):
        with patch.object(v, 'run', side_effect=[completed(), completed(stdout='build/stale.OBJ\0')]):
            self.assertFalse(v.git_hygiene())
        self.assertIn('stale.OBJ', v.results[-1]['detail'])

    def test_git_paths_are_not_line_split(self):
        with patch.object(v, 'run', return_value=completed(stdout='src/a space.cpp\0src/日本語.h\0')):
            self.assertEqual(v.tracked_files({'.cpp', '.h'}), [Path('src/a space.cpp'), Path('src/日本語.h')])

    def test_cppcheck_nonzero_without_findings(self):
        with patch.object(v, 'which', return_value='cppcheck'), patch.object(v, 'run', return_value=completed(127)):
            self.assertFalse(v.cppcheck())
        self.assertEqual(v.results[-1]['status'], 'FAIL')

    def test_cppcheck_selects_cxx23(self):
        with patch.object(v, 'which', return_value='cppcheck'), patch.object(v, 'run', return_value=completed()) as run:
            self.assertTrue(v.cppcheck())
        self.assertIn('--std=c++23', run.call_args.args[0])

    def test_cppcheck_missing(self):
        with patch.object(v, 'which', return_value=None):
            self.assertTrue(v.cppcheck())  # optional audit tool
        self.assertEqual(v.results[-1]['status'], 'UNAVAILABLE')

    def test_analyze_records_warnings(self):
        with patch.object(v, 'which', return_value='cl'), patch.object(v, 'run', return_value=completed(stdout='main.cpp(10): warning C6001: example')):
            self.assertTrue(v.msvc_analyze())
        self.assertIn('2 warnings recorded', v.results[-1]['detail'])

    def test_compile_database_preserves_spaces(self):
        with tempfile.TemporaryDirectory(prefix='sw space ') as temp:
            root = Path(temp)
            unit = root / 'src' / 'settings_editor.cpp'
            with patch.object(v, 'ROOT', root), patch.object(v, 'translation_units', return_value=[unit]):
                db = json.loads(v.compile_database().read_text(encoding='utf-8'))
            self.assertEqual(db[0]['arguments'][-1], str(unit))
            self.assertIn('/utf-8', db[0]['arguments'])
            self.assertIn('/clang:-std=c++23', db[0]['arguments'])
            self.assertNotIn(v.MSVC_STD, db[0]['arguments'])
            self.assertIn(v.EDITOR_ONLY, db[0]['arguments'])
            self.assertNotIn('command', db[0])

    def test_gate_only_builds_in_isolated_tree(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(v.tempfile, 'mkdtemp', return_value=temp), patch.object(v, 'which', return_value='cl'), patch.object(v, 'run', return_value=completed()) as run:
            self.assertTrue(v.build_and_tests())
            run.assert_called_once()
            args = run.call_args.args[0]
            self.assertTrue(args[1].endswith('release_gate.py'))
            self.assertEqual(Path(args[-1]), Path(temp) / 'gate')
            self.assertFalse(Path(args[-1]).exists())

    def test_incomplete_quick_is_not_pass_and_skips_gate(self):
        with patch('sys.argv', ['verify', '--full']), patch.object(v, 'which', return_value=None), patch.object(v, 'git_hygiene', return_value=True), patch.object(v, 'build_and_tests') as gate:
            self.assertEqual(v.main(), 1)
        gate.assert_not_called()
        self.assertEqual(v.results[-1]['status'], 'SKIP')
        self.assertIn('INCOMPLETE', self.output.getvalue())

    def test_missing_audit_tools_are_not_pass(self):
        with patch('sys.argv', ['verify', '--audit']), patch.object(v, 'which', return_value=None), patch.object(v, 'git_hygiene', return_value=True):
            self.assertEqual(v.main(), 0)  # optional tools do not fail the audit
        self.assertEqual([r['status'] for r in v.results], ['UNAVAILABLE'] * 3)
        self.assertIn('INCOMPLETE', self.output.getvalue())

    def test_gate_workspace_precedes_out(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(v.tempfile, 'mkdtemp', return_value=temp), patch.object(v, 'which', return_value='cl'), patch.object(v, 'run', return_value=completed()) as run:
            self.assertTrue(v.build_and_tests())
            args = run.call_args.args[0]
            self.assertEqual(args[-4], '--workspace')
            self.assertEqual(args[-2], '--out')
            self.assertEqual(args[-1], str(Path(temp) / 'gate'))


class ParallelStageTests(unittest.TestCase):
    """The stages race several subprocesses, so ordering must not be data driven."""

    def setUp(self):
        v.results.clear()
        self.addCleanup(v.results.clear)
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))

    def test_parallel_map_preserves_input_order(self):
        import time as clock

        def slow(value):
            clock.sleep(0.01 * (4 - value))
            return value

        self.assertEqual(v.parallel_map([1, 2, 3, 4], slow), [1, 2, 3, 4])

    def test_parallel_map_runs_serially_for_one_item(self):
        calls = []
        self.assertEqual(v.parallel_map([7], lambda item: calls.append(item) or item), [7])
        self.assertEqual(calls, [7])

    def test_worker_limit_respects_jobs_and_cap(self):
        with patch.dict(v.os.environ, {'SHADERWALL_JOBS': '3'}):
            self.assertEqual(v.worker_limit([1] * 99), 3)
        with patch.dict(v.os.environ, {'SHADERWALL_JOBS': '3'}):
            self.assertEqual(v.worker_limit([1, 2]), 2)
        with patch.dict(v.os.environ, {'SHADERWALL_JOBS': ''}), patch.object(v.os, 'cpu_count', return_value=64):
            self.assertEqual(v.worker_limit([1] * 99), v.WORKER_CAP)

    def test_syntax_checks_every_unit_and_names_the_failure(self):
        units = [Path('src/a.cpp'), Path('src/b.cpp'), Path('src/c.cpp')]
        failure = completed(1, stdout='src/b.cpp(3): error C2065: undeclared')

        def fake_run(args, **kwargs):
            return failure if args[-1] == str(units[1]) else completed()

        with patch.object(v, 'which', return_value='cl'), patch.object(v, 'translation_units', return_value=units), patch.object(v, 'run', side_effect=fake_run) as run:
            self.assertFalse(v.syntax())
        self.assertEqual(run.call_count, 3)
        self.assertIn('b.cpp: src/b.cpp(3): error C2065', v.results[-1]['detail'])
        self.assertNotIn('a.cpp', v.results[-1]['detail'])

    def test_formatting_uses_one_invocation_for_many_files(self):
        files = [Path('src/a.cpp'), Path('src/b.cpp'), Path('tests/c.cpp')]
        with patch.object(v, 'which', return_value='clang-format'), patch.object(v, 'tracked_files', return_value=files), patch.object(v, 'run', return_value=completed()) as run:
            self.assertTrue(v.formatting())
        self.assertEqual(run.call_count, 1)
        self.assertEqual(run.call_args.args[0][-3:], [str(f) for f in files])
        self.assertIn('3 files already formatted', v.results[-1]['detail'])

    def test_formatting_names_the_differing_file(self):
        files = [Path('src/a.cpp'), Path('src/b.cpp')]
        differ = completed(1, stderr='src/b.cpp: warning: code should be clang-formatted [-Wclang-format-violations]')
        with patch.object(v, 'which', return_value='clang-format'), patch.object(v, 'tracked_files', return_value=files), patch.object(v, 'run', return_value=differ):
            self.assertFalse(v.formatting())
        self.assertIn('1 files differ', v.results[-1]['detail'])
        self.assertIn('b.cpp', v.results[-1]['detail'])
        self.assertNotIn('a.cpp', v.results[-1]['detail'])

    def test_formatting_unattributed_diagnostic_still_fails(self):
        files = [Path('src/a.cpp')]
        with patch.object(v, 'which', return_value='clang-format'), patch.object(v, 'tracked_files', return_value=files), patch.object(v, 'run', return_value=completed(2)):
            self.assertFalse(v.formatting())
        self.assertEqual(v.results[-1]['status'], 'FAIL')


class TidyCacheTests(unittest.TestCase):
    def setUp(self):
        v.results.clear()
        self.addCleanup(v.results.clear)
        self._out = io.StringIO()
        self.enterContext(contextlib.redirect_stdout(self._out))
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.src = self.root / 'src'
        self.src.mkdir()
        self.unit = self.src / 'main.cpp'
        self.unit.write_text('int main(){return 0;}\n', encoding='utf-8')
        self.cache = self.root / 'cache.json'
        self.db = self.root / 'build' / 'compile_commands.json'
        self.db.parent.mkdir()
        self.db.write_text(json.dumps([{'directory': str(self.root), 'file': str(self.unit), 'arguments': ['clang-cl', '-c', str(self.unit)]}]), encoding='utf-8')

    def patch(self, runner):
        enter = contextlib.ExitStack()
        self.addCleanup(enter.close)
        enter.enter_context(patch.object(v, 'which', return_value='clang-tidy'))
        enter.enter_context(patch.object(v, 'SRC', self.src))
        enter.enter_context(patch.object(v, 'IMGUI', self.root / 'imgui'))
        enter.enter_context(patch.object(v, 'ROOT', self.root))
        enter.enter_context(patch.object(v, 'CACHE_PATH', self.cache))
        enter.enter_context(patch.object(v, 'compile_database', return_value=self.db))
        enter.enter_context(patch.object(v, 'translation_units', return_value=[self.unit]))
        return enter.enter_context(patch.object(v, 'run', side_effect=runner))

    def runner(self, text, code=0):
        def fake(args, **kwargs):
            if '--version' in args:
                return completed(0, stdout='LLVM version 23.1.5')
            return completed(code, stdout=text)
        return fake

    def test_clean_unit_is_cached_and_reused(self):
        run = self.patch(self.runner('main.cpp:10: warning: example [-Wfoo]'))
        self.assertTrue(v.tidy())
        self.assertIn('1 warning(s) baselined', self.output())
        tidy_calls = [c for c in run.call_args_list if '--version' not in c.args[0]]
        self.assertEqual(len(tidy_calls), 1)
        self.assertTrue(self.cache.is_file())
        self.assertTrue(v.tidy())
        self.assertIn('1 cached', v.results[-1]['detail'])
        tidy_calls = [c for c in run.call_args_list if '--version' not in c.args[0]]
        self.assertEqual(len(tidy_calls), 1)  # no second subprocess

    def test_cache_is_bypassed_without_use_cache(self):
        self.patch(self.runner('main.cpp:10: warning: example [-Wfoo]'))
        self.assertTrue(v.tidy())
        before = len(self.cache.read_bytes())
        run = self.patch(self.runner('main.cpp:10: warning: example [-Wfoo]'))
        self.assertTrue(v.tidy(use_cache=False))
        tidy_calls = [c for c in run.call_args_list if '--version' not in c.args[0]]
        self.assertEqual(len(tidy_calls), 1)
        self.assertNotIn('cached', v.results[-1]['detail'])
        self.assertEqual(len(self.cache.read_bytes()), before)

    def test_failed_unit_is_never_cached(self):
        self.patch(self.runner('main.cpp:3:10: error: expected expression'))
        self.assertFalse(v.tidy())
        self.assertEqual(v.results[-1]['status'], 'FAIL')
        cached = json.loads(self.cache.read_text(encoding='utf-8')) if self.cache.is_file() else {'tidy': {}}
        self.assertEqual(cached['tidy'], {})

    def test_header_change_invalidates_the_key(self):
        with self.patch(self.runner('')):
            header = self.src / 'ui.h'
            header.write_text('#pragma once\n', encoding='utf-8')
            first = v.header_digest()
            header.write_text('#pragma once\n// changed\n', encoding='utf-8')
            self.assertNotEqual(v.header_digest(), first)

    def test_key_depends_on_unit_content_and_flags(self):
        with self.patch(self.runner('')):
            common = v.header_digest()
            baseline = v.tidy_key(self.unit, ['clang-cl', '-c'], common, 'v1')
            self.assertEqual(baseline, v.tidy_key(self.unit, ['clang-cl', '-c'], common, 'v1'))
            self.assertNotEqual(baseline, v.tidy_key(self.unit, ['clang-cl', '-O2'], common, 'v1'))
            self.assertNotEqual(baseline, v.tidy_key(self.unit, ['clang-cl', '-c'], common, 'v2'))
            self.unit.write_text('int main(){return 1;}\n', encoding='utf-8')
            self.assertNotEqual(baseline, v.tidy_key(self.unit, ['clang-cl', '-c'], common, 'v1'))

    def output(self):
        return self._out.getvalue()


if __name__ == '__main__':
    unittest.main()
