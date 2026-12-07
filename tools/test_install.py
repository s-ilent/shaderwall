import os
from pathlib import Path
from unittest.mock import patch
import unittest
import install


class InstallTargetTests(unittest.TestCase):
    def test_localappdata_is_honoured(self):
        with patch.dict(os.environ, {'LOCALAPPDATA': r'C:\isolated\LocalAppData'}):
            target = install.default_target()
        self.assertEqual(target, Path(r'C:\isolated\LocalAppData') / 'ShaderWall' / 'app')

    def test_falls_back_to_the_user_profile_without_localappdata(self):
        environment = {k: v for k, v in os.environ.items() if k != 'LOCALAPPDATA'}
        with patch.dict(os.environ, environment, clear=True):
            target = install.default_target()
        self.assertEqual(target, Path.home() / 'AppData' / 'Local' / 'ShaderWall' / 'app')

    def test_isolated_and_live_targets_differ(self):
        # The release gate overrides LOCALAPPDATA; that must not resolve to the
        # same directory as the user's own install.
        with patch.dict(os.environ, {'LOCALAPPDATA': r'C:\isolated\LocalAppData'}):
            isolated = install.default_target()
        with patch.dict(os.environ, {k: v for k, v in os.environ.items() if k != 'LOCALAPPDATA'}, clear=True):
            live = install.default_target()
        self.assertNotEqual(isolated, live)


if __name__ == '__main__':
    unittest.main()
