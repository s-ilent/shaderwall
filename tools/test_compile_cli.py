"""Behaviour of the shared HLSL compiler frontend.

These exercise the executable the build tooling and the packaged import path use,
so the checks that matter are the ones a packaged install would hit: the compiler
loads without an SDK, flags and diagnostics are the shared policy, includes are
refused rather than resolved from an arbitrary working directory, and a failure
never leaves a file behind.
"""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CANDIDATES = (ROOT / 'ShaderWallCompile.exe', ROOT / 'build' / 'bin' / 'ShaderWallCompile.exe')

SIMPLEST = 'float4 main(float4 p : SV_Position) : SV_Target { return float4(1,0,0,1); }'


def find_compiler():
    for path in CANDIDATES:
        if path.is_file():
            return path
    return None


class CompilerFrontendTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exe = find_compiler()

    def setUp(self):
        if self.exe is None:
            self.skipTest('ShaderWallCompile.exe is not built')
        self.tmp = tempfile.TemporaryDirectory(prefix='shaderwall-cli-')
        self.addCleanup(self.tmp.cleanup)
        self.d = Path(self.tmp.name)

    def run_cli(self, *args):
        return subprocess.run([str(self.exe), *map(str, args)], capture_output=True, text=True)

    def stage(self, text, name='input.hlsl'):
        path = self.d / name
        path.write_text(text, encoding='utf-8')
        return path

    def test_version(self):
        result = self.run_cli('--version')
        self.assertEqual(result.returncode, 0)
        self.assertTrue(result.stdout.startswith('ShaderWallCompile '), result.stdout)

    def test_compiler_identity(self):
        # The loader must name a real module and say whether it is the pinned
        # copy, which is what proves the packaged DLL is the one in use.
        result = self.run_cli('--compiler')
        self.assertEqual(result.returncode, 0, result.stderr)
        location, _, rest = result.stdout.partition(' ')
        self.assertIn(location, ('pinned', 'system'))
        self.assertTrue(rest.strip().lower().endswith('d3dcompiler_47.dll'), result.stdout)

    def test_compiles_without_sdk(self):
        source = self.stage(SIMPLEST)
        output = self.d / 'out.dxbc'
        result = self.run_cli('--input', source, '--output', output, '--profile', 'ps_5_0')
        self.assertEqual(result.returncode, 0, result.stderr)
        data = output.read_bytes()
        self.assertEqual(data[:4], b'DXBC')
        self.assertEqual(int.from_bytes(data[24:28], 'little'), len(data))

    def test_utf8_bom_is_accepted(self):
        source = self.d / 'bom.hlsl'
        source.write_bytes(b'\xef\xbb\xbf' + SIMPLEST.encode())
        output = self.d / 'bom.dxbc'
        result = self.run_cli('--input', source, '--output', output)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(output.read_bytes()[:4], b'DXBC')

    def test_diagnostics_name_the_failure(self):
        source = self.stage('float4 main(float4 p : SV_Position) : SV_Target { return nope; }')
        output = self.d / 'bad.dxbc'
        result = self.run_cli('--input', source, '--output', output, '--name', 'broken.hlsl')
        self.assertEqual(result.returncode, 1)
        self.assertIn('error', result.stderr.lower())
        # Naming the source is what makes an importer diagnostic traceable.
        self.assertIn('broken.hlsl', result.stderr)
        self.assertFalse(output.exists())

    def test_includes_are_refused(self):
        # A self-contained source is the policy; resolving from the working
        # directory would make a build depend on where it started.
        sibling = self.d / 'included.hlsl'
        sibling.write_text('float helper() { return 1; }\n', encoding='utf-8')
        source = self.stage('#include "included.hlsl"\n' + SIMPLEST)
        output = self.d / 'include.dxbc'
        result = self.run_cli('--input', source, '--output', output)
        self.assertEqual(result.returncode, 1)
        self.assertIn('included.hlsl', result.stderr)
        self.assertFalse(output.exists())

    def test_check_does_not_write(self):
        source = self.stage(SIMPLEST)
        output = self.d / 'unused.dxbc'
        result = self.run_cli('--input', source, '--check')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(output.exists())

    def test_usage_errors(self):
        self.assertEqual(self.run_cli().returncode, 2)
        self.assertEqual(self.run_cli('--input', self.stage(SIMPLEST)).returncode, 2)
        self.assertEqual(self.run_cli('--input', self.stage(SIMPLEST), '--output', self.d / 'a.dxbc', '--profile').returncode, 2)

    def test_missing_input_is_reported(self):
        result = self.run_cli('--input', self.d / 'absent.hlsl', '--output', self.d / 'a.dxbc')
        self.assertEqual(result.returncode, 1)
        self.assertIn('input', result.stderr.lower())


if __name__ == '__main__':
    unittest.main(verbosity=2)
