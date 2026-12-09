"""Scope planning must expand uncertain inputs, not silently miss tests."""
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

from verify_selection import VALIDATOR_GROUPS, ordered_groups, plan, resolve_shader, snapshot, targets_for


class SelectionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / 'shaders').mkdir()
        (self.root / 'shaders/defaults.toml').write_text('''[default]
sdr = "gradient"
hdr = "gradient"
[[bundled]]
id = "gradient"
file = "gradient.hlsl"
title = "Gradient"
[[bundled]]
id = "culture"
file = "culture.swg"
title = "Culture"
''', encoding='utf-8')
        for name in ('gradient.hlsl', 'culture.swg', 'fixture.glsl'):
            (self.root / 'shaders' / name).write_text('source')
        self.before = {'schema': 1, 'context': 'ctx', 'files': {'shaders/gradient.hlsl': 'a', 'shaders/culture.swg': 'b', 'tests/settings_test.cpp': 'c', 'tests/graph_abi_test.cpp': 'd', 'src/renderer.h': 'e', 'shaders/defaults.toml': 'f'}}

    def changed(self, *paths):
        return dict(self.before, files={**self.before['files'], **{p: 'changed' for p in paths}})

    def test_no_baseline_or_changed_environment_is_full(self):
        self.assertTrue(plan(self.root, None, self.before).full)
        self.assertTrue(plan(self.root, self.before, dict(self.before, context='new')).full)
        self.assertTrue(plan(self.root, self.before, None).full)

    def test_unchanged_runs_smoke_not_cached_pass(self):
        p = plan(self.root, self.before, self.before)
        self.assertFalse(p.full)
        self.assertEqual(p.groups, ('smoke',))
        self.assertIn('settings_test', p.targets)
        self.assertNotIn('ShaderWall', p.targets)

    def test_leaf_test_selects_own_group(self):
        p = plan(self.root, self.before, self.changed('tests/settings_test.cpp'))
        self.assertFalse(p.full)
        self.assertEqual(p.groups, ('settings',))
        self.assertIn('settings_test', p.targets)
        self.assertNotIn('hdr_abi_test', p.targets)

    def test_multiple_consumers_and_explicit_graph_dependency(self):
        p = plan(self.root, self.before, self.changed('tests/graph_abi_test.cpp'))
        self.assertEqual(p.groups, ('graph', 'performance'))
        self.assertEqual(ordered_groups(['performance']), ('graph', 'performance'))
        self.assertIn('ShaderWallCompile', targets_for(['performance']))
        self.assertEqual(len(p.targets), len(set(p.targets)))

    def test_native_shader_uses_both_backends_and_existing_regressions(self):
        p = plan(self.root, self.before, self.changed('shaders/gradient.hlsl'))
        self.assertFalse(p.full)
        self.assertEqual(p.shaders, ('shaders/gradient.hlsl',))
        self.assertTrue({'shader', 'settings', 'hdr', 'editor', 'multi', 'saver'} <= set(p.groups))
        self.assertTrue({'shader_verify_d3d11', 'shader_verify_d3d12'} <= set(p.targets))
        self.assertNotIn('locale_test', p.targets)

    def test_graph_shader_includes_graph_consumers(self):
        p = plan(self.root, self.before, self.changed('shaders/culture.swg'))
        self.assertFalse(p.full)
        self.assertTrue({'graph', 'performance', 'shader'} <= set(p.groups))

    def test_shared_renderer_and_unknown_changes_are_full(self):
        self.assertTrue(plan(self.root, self.before, self.changed('src/renderer.h')).full)
        self.assertTrue(plan(self.root, self.before, self.changed('shaders/defaults.toml')).full)

    def test_add_remove_rename_are_full(self):
        self.assertTrue(plan(self.root, self.before, self.changed('tests/new_test.cpp')).full)
        removed = dict(self.before, files={k:v for k,v in self.before['files'].items() if k != 'tests/settings_test.cpp'})
        self.assertTrue(plan(self.root, self.before, removed).full)
        renamed = dict(removed, files={**removed['files'], 'tests/new_name.cpp':'c'})
        self.assertTrue(plan(self.root, self.before, renamed).full)

    def test_resolver_supports_id_title_filename_and_relative_path(self):
        for name in ('gradient', 'bundled:gradient', 'Gradient', 'gradient.hlsl', 'shaders/gradient.hlsl'):
            self.assertEqual(resolve_shader(self.root, name), 'shaders/gradient.hlsl')
        self.assertEqual(resolve_shader(self.root, 'culture'), 'shaders/culture.swg')
        for invalid in ('missing', '../gradient.hlsl', 'shaders/../gradient.hlsl', 'fixture.glsl'):
            with self.assertRaises(ValueError):resolve_shader(self.root, invalid)

    def test_unsafe_catalogue_path_is_rejected(self):
        with (self.root / 'shaders/defaults.toml').open('a') as f:
            f.write('\n[[bundled]]\nid="bad"\nfile="../bad.hlsl"\n')
        with self.assertRaises(ValueError):resolve_shader(self.root, 'bad')

    def test_new_shader_full_fallback_still_draws_payload(self):
        (self.root / 'shaders/new.hlsl').write_text('source')
        p = plan(self.root, self.before, self.changed('shaders/new.hlsl'))
        self.assertTrue(p.full)
        self.assertEqual(p.shaders, ('shaders/new.hlsl',))

    def test_validator_targets_cover_script_executables(self):
        root = Path(__file__).resolve().parents[1]
        if not (root / 'validate_settings.cmd').is_file():
            self.skipTest('Run in ShaderWall checkout to check real validator scripts')
        for group in VALIDATOR_GROUPS:
            with self.subTest(group=group):
                script = (root / f'validate_{group}.cmd').read_text(encoding='utf-8')
                binaries = re.findall(r'build\\(?:validation|bin)\\([\w-]+)\.(?:exe|scr)', script, re.I)
                required = {'saver-integration' if name == 'saver-test' else name for name in binaries}
                self.assertTrue(required <= set(targets_for([group])), required - set(targets_for([group])))

    def test_real_git_snapshot_includes_untracked_and_removed_files(self):
        subprocess.run(['git','init','-q'], cwd=self.root, check=True)
        subprocess.run(['git','add','shaders/defaults.toml'], cwd=self.root, check=True)
        first = snapshot(self.root, {})
        self.assertIn('shaders/gradient.hlsl', first['files'])
        self.assertIn('shaders/defaults.toml', first['files'])
        (self.root / 'shaders/defaults.toml').unlink()
        second = snapshot(self.root, {})
        self.assertNotIn('shaders/defaults.toml', second['files'])
        self.assertTrue(plan(self.root, first, second).full)


if __name__ == '__main__':
    unittest.main()
