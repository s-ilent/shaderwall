import tempfile
from pathlib import Path
import unittest
from verify_build_impact import inventory, observation


class ImpactTests(unittest.TestCase):
    def setUp(self):
        self.targets = {'editor': ('theme_test', 'ShaderWallSettings'), 'settings': ('settings_test',), 'shader': ('shader_verify_d3d12',)}
        self.old = {'schema': 1, 'context': 'ctx', 'outputs': {'validation/theme_test.exe': 'a', 'validation/settings_test.exe': 'b'},
                    'inputs': {'src/theme_model.h': 'a', 'src/renderer.h': 'b', 'shaders/a.hlsl': 'c'}}

    def current(self, outputs=None, inputs=None, **kwargs):
        return dict(self.old, outputs={**self.old['outputs'], **(outputs or {})}, inputs={**self.old['inputs'], **(inputs or {})}, **kwargs)

    def test_leaf_observation(self):
        r = observation(self.old, self.current({'validation/theme_test.exe': 'new'}, {'src/theme_model.h': 'new'}), self.targets)
        self.assertEqual(r['candidate_groups'], ['editor', 'python', 'smoke'])
        self.assertTrue(r['full_required'])

    def test_unmapped_and_non_cpp(self):
        old = self.current({'validation/unknown.exe': 'a'})
        new = self.current({'validation/unknown.exe': 'b'})
        self.assertEqual(observation(old, new, self.targets)['unmapped_outputs'], ['validation/unknown.exe'])
        self.assertIn('Non-C++', observation(self.old, self.current(inputs={'shaders/a.hlsl': 'new'}), self.targets)['reason'])

    def test_shared_and_context(self):
        self.assertIn('Shared renderer', observation(self.old, self.current(inputs={'src/renderer.h': 'new'}), self.targets)['reason'])
        new = dict(self.old, context='other')
        self.assertIn('context', observation(self.old, new, self.targets)['reason'])
        self.assertIn('baseline', observation(None, new, self.targets)['reason'])

    def test_inventory_real_content(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for folder in ('bin', 'validation'):
                (root / 'build' / folder).mkdir(parents=True)
            path = root / 'build/bin/ShaderWall.exe'
            path.write_bytes(b'abc')
            old = inventory(root)
            path.write_bytes(b'def')
            self.assertNotEqual(old, inventory(root))
            (root / 'build/bin/dummy.txt').write_text('ignored')
            self.assertEqual(len(inventory(root)), 1)

    def test_added_output_is_full(self):
        self.assertIn('inventory', observation(self.old, self.current({'validation/new.exe': 'a'}), self.targets)['reason'])


if __name__ == '__main__': unittest.main()
