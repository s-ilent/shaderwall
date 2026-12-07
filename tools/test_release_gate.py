import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import release_gate as g


class ToolDiscoveryTests(unittest.TestCase):
    def test_inherited_value_wins(self):
        with tempfile.TemporaryDirectory() as temp:
            pinned = Path(temp) / 'fxc.exe'
            pinned.write_bytes(b'MZ')
            with patch.dict(os.environ, {'SHADERWALL_FXC': str(pinned)}):
                self.assertEqual(g.find_tool('SHADERWALL_FXC', 'fxc.exe'), str(pinned))

    def test_windows_sdk_is_searched_beyond_path(self):
        # The SDK bin directory is not on PATH by default, so discovery must look
        # in the documented SDK root rather than relying on which only.
        with tempfile.TemporaryDirectory() as temp:
            sdk = Path(temp) / 'Windows Kits' / '10' / 'bin' / '10.0.26100.0' / 'x64'
            sdk.mkdir(parents=True)
            (sdk / 'fxc.exe').write_bytes(b'MZ')
            environment = {k: v for k, v in os.environ.items() if k != 'SHADERWALL_FXC'}
            environment['ProgramFiles(x86)'] = temp
            with patch.dict(os.environ, environment, clear=True), patch.object(g.shutil, 'which', return_value=None):
                self.assertEqual(g.find_tool('SHADERWALL_FXC', 'fxc.exe'), str(sdk / 'fxc.exe'))

    def test_newest_sdk_is_preferred(self):
        with tempfile.TemporaryDirectory() as temp:
            for version in ('10.0.22000.0', '10.0.26100.0'):
                sdk = Path(temp) / 'Windows Kits' / '10' / 'bin' / version / 'x64'
                sdk.mkdir(parents=True)
                (sdk / 'fxc.exe').write_bytes(b'MZ')
            environment = {k: v for k, v in os.environ.items() if k != 'SHADERWALL_FXC'}
            environment['ProgramFiles(x86)'] = temp
            with patch.dict(os.environ, environment, clear=True), patch.object(g.shutil, 'which', return_value=None):
                found = g.find_tool('SHADERWALL_FXC', 'fxc.exe')
            self.assertIn('10.0.26100.0', found)

    def test_missing_tool_returns_none(self):
        environment = {k: v for k, v in os.environ.items() if k != 'SHADERWALL_FXC'}
        environment['ProgramFiles(x86)'] = os.path.join(os.sep, 'nonexistent-sdk-root')
        with patch.dict(os.environ, environment, clear=True), patch.object(g.shutil, 'which', return_value=None):
            self.assertIsNone(g.find_tool('SHADERWALL_FXC', 'fxc.exe'))

    def test_tool_paths_omits_unresolved(self):
        with patch.object(g, 'find_tool', side_effect=lambda env, exe: '/x/' + exe if exe == 'fxc.exe' else None):
            paths = g.tool_paths()
        self.assertEqual(paths, {'SHADERWALL_FXC': '/x/fxc.exe'})


if __name__ == '__main__':
    unittest.main()
