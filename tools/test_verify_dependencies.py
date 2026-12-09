"""Cache invariants, including an actual clang-cl compile when available."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

from verify_dependencies import DependencyCache, canonical, trace_paths


class CacheTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name) / 'tree'
        self.root.mkdir()
        self.store = Path(self.tmp.name) / 'cache.json'
        self.tool = Path(self.tmp.name) / 'compiler'
        self.tool.write_bytes(b'compiler v1')
        self.a = self.root / 'a.cpp'
        self.b = self.root / 'b.cpp'
        self.h = self.root / 'shared.h'
        self.leaf = self.root / 'leaf.h'
        self.shader = self.root / 'wallpaper.hlsl'
        self.a.write_text('#include "shared.h"\n#include "leaf.h"\nint a;\n')
        self.b.write_text('#include "shared.h"\nint b;\n')
        self.h.write_text('#pragma once\n')
        self.leaf.write_text('#pragma once\n')
        self.shader.write_text('shader 1')
        self.args = ['compiler', '/Zs']
        self.result = {'exit': 0, 'errors': 0, 'warnings': 1}

    def cache(self, **kwargs):
        return DependencyCache(self.root, self.store, tools=[self.tool],
                               environment=kwargs.pop('environment', {}),
                               include_roots=[], **kwargs)

    def seed(self):
        c = self.cache()
        self.assertTrue(c.remember(self.a, self.args, [canonical(self.h), canonical(self.leaf)], self.result))
        self.assertTrue(c.remember(self.b, self.args, [canonical(self.h)], self.result))
        c.save()

    def hits(self, c=None):
        c = c or self.cache()
        return [bool(c.lookup(unit, self.args)) for unit in (self.a, self.b)]

    def test_warm_and_shader_edit(self):
        self.seed()
        self.assertEqual(self.hits(), [True, True])
        self.shader.write_text('shader 2')
        self.assertEqual(self.hits(), [True, True])

    def test_disabled_cache_does_not_reuse_or_modify(self):
        self.seed()
        before = self.store.read_bytes()
        c = self.cache(enabled=False)
        self.assertIsNone(c.lookup(self.a, self.args))
        self.assertFalse(c.remember(self.a, self.args, [canonical(self.h)], self.result))
        c.save()
        self.assertEqual(self.store.read_bytes(), before)

    def test_leaf_source_edit_only_invalidates_consumer(self):
        self.seed()
        self.b.write_text(self.b.read_text() + '// changed\n')
        self.assertEqual(self.hits(), [True, False])

    def test_baselined_warning_count_survives_cache(self):
        self.seed()
        self.assertEqual(self.cache().lookup(self.a, self.args), self.result)

    def test_leaf_header_edit_only_invalidates_consumer(self):
        self.seed()
        stat = self.leaf.stat()
        self.leaf.write_text('#pragma two!\n')
        os.utime(self.leaf, ns=(stat.st_atime_ns, stat.st_mtime_ns))
        self.assertEqual(self.hits(), [False, True])

    def test_shared_header_edit_invalidates_both(self):
        self.seed()
        self.h.write_text('#pragma once\n// shared edit\n')
        self.assertEqual(self.hits(), [False, False])

    def test_new_include_name_invalidates_shadowing(self):
        self.seed()
        (self.root / 'other.h').write_text('')
        self.assertEqual(self.hits(), [False, False])

    def test_removed_and_renamed_dependencies(self):
        self.seed()
        self.leaf.rename(self.root / 'renamed.h')
        self.assertEqual(self.hits(), [False, False])
        (self.root / 'renamed.h').unlink()
        self.assertEqual(self.hits(), [False, False])

    def test_compiler_flags_environment_config(self):
        self.seed()
        self.assertIsNone(self.cache().lookup(self.a, self.args + ['/DOTHER']))
        self.assertEqual(self.hits(self.cache(environment={'INCLUDE': 'changed'})), [False, False])
        self.tool.write_bytes(b'compiler v2')
        self.assertEqual(self.hits(), [False, False])
        self.seed()
        (self.root / '.clang-tidy').write_text('Checks: "*"')
        self.assertEqual(self.hits(), [False, False])

    def test_failure_and_incomplete_trace_are_never_cached(self):
        c = self.cache()
        self.assertFalse(c.remember(self.a, self.args, [canonical(self.h)], {'exit': 1, 'errors': 1}))
        self.assertFalse(c.remember(self.b, self.args, None, self.result))
        c.save()
        self.assertEqual(self.hits(), [False, False])

    def test_untracked_optional_include_path_disables_cache(self):
        self.a.write_text('#include "shared.h"\n#if __has_include(HEADER)\n#endif\n')
        c = self.cache()
        self.assertFalse(c.remember(self.a, self.args, [canonical(self.h)], self.result))

    def test_trace_outside_inventory_disables_cache(self):
        c = self.cache()
        self.assertFalse(c.remember(self.a, self.args, [canonical(self.tool)], self.result))

    def test_trace_parser(self):
        self.assertEqual(trace_paths(f'Note: including file: {self.h}\n Note: including file: {self.leaf}', 'msvc', self.root), {canonical(self.h), canonical(self.leaf)})
        self.assertEqual(trace_paths(f'. {self.h}\n.. {self.leaf}\nwarning: something', 'clang', self.root), {canonical(self.h), canonical(self.leaf)})
        self.assertIsNone(trace_paths('Note: including file: missing.h', 'msvc', self.root))
        self.assertIsNone(trace_paths('no trace', 'clang', self.root))

    def test_no_publish_after_dependency_changes(self):
        c = self.cache()
        self.assertTrue(c.remember(self.a, self.args, [canonical(self.h), canonical(self.leaf)], self.result))
        self.leaf.write_text('changed')
        c.save()
        self.assertEqual(self.hits(), [False, False])

    @unittest.skipUnless(shutil.which('clang-cl'), 'clang-cl unavailable')
    def test_real_compiler_transitive_failure(self):
        # Includes a transitive header, then changes its bytes while preserving
        # its mtime. A real compile must reject the edited program.
        self.a.write_text('#include "shared.h"\nint a = ANSWER;\n')
        self.h.write_text('#include "leaf.h"\n')
        self.leaf.write_text('#define ANSWER 42\n')
        clang = shutil.which('clang-cl')
        argv = [clang, '/Zs', '/showIncludes', str(self.a)]
        def new():
            return DependencyCache(self.root, self.store, tools=[clang], environment={}, include_roots=[])
        calls = []
        def verify():
            c = new()
            hit = c.lookup(self.a, argv)
            if hit is not None:
                return hit['exit']
            calls.append(1)
            run = subprocess.run(argv, cwd=self.root, capture_output=True, text=True)
            result = {'exit': run.returncode, 'errors': int(run.returncode != 0)}
            c.remember(self.a, argv, trace_paths(run.stdout + run.stderr, 'msvc', self.root), result)
            c.save()
            return run.returncode
        self.assertEqual(verify(), 0)
        self.assertEqual(verify(), 0)
        self.assertEqual(len(calls), 1)
        stamp = self.leaf.stat()
        self.leaf.write_text('#define ANSWER !!\n')
        os.utime(self.leaf, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
        self.assertNotEqual(verify(), 0)
        self.assertNotEqual(verify(), 0)
        self.assertEqual(len(calls), 3)


if __name__ == '__main__':
    unittest.main()
