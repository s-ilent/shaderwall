"""All exact tests have an explicit owner; no GPU test enters the CPU pool."""
from pathlib import Path
import unittest
import re
from verify_selection import (D3D12_POLICY_TESTS, D3D12_EXACT_TESTS,
                              D3D12_EXTENDED_TESTS, targets_for)
from verify_schedule import native_jobs


class GpuScopeTests(unittest.TestCase):
    def test_policy_exact_extended_disjoint(self):
        groups = (*D3D12_POLICY_TESTS, *D3D12_EXACT_TESTS, *D3D12_EXTENDED_TESTS)
        self.assertEqual(len(groups), len(set(groups)))
        self.assertEqual(len(groups), 18)

    def test_builds_all_selected_tests(self):
        targets = set(targets_for(['dxc']))
        self.assertTrue(set(D3D12_POLICY_TESTS + D3D12_EXACT_TESTS) <= targets)
        self.assertFalse(set(D3D12_EXTENDED_TESTS) & targets)
        self.assertIn('readback_batch_test', targets_for(['shader']))

    def test_only_cpu_policy_jobs(self):
        names = {j.name.removeprefix('cpu-') for j in native_jobs(Path('validation'), ['dxc'])}
        self.assertEqual(names, set(D3D12_POLICY_TESTS))
        self.assertIn('cpu-readback_batch_test', {j.name for j in native_jobs(Path('validation'), ['shader'])})

    def test_real_zig_cohort(self):
        root = Path(__file__).resolve().parents[1]
        if not (root / 'build.zig').is_file():
            self.skipTest('Run in actual repository to check DXC target roster')
        build = (root / 'build.zig').read_text(encoding='utf-8')
        targets = set(re.findall(r'"(d3d12_\w+_test)"', build))
        self.assertEqual(targets, set(D3D12_POLICY_TESTS + D3D12_EXACT_TESTS + D3D12_EXTENDED_TESTS))


if __name__ == '__main__':
    unittest.main()
