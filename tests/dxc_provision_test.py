"""Offline tests of pinned-archive provisioning with synthetic archives.
The real archive's integrity and Windows DLL execution are separate native gates.
"""
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

spec = importlib.util.spec_from_file_location('fetch_dxc', Path(__file__).resolve().parents[1] / 'tools' / 'fetch_dxc.py')
dxc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dxc)

class ProvisionTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.base = Path(self.tmp.name)
        self.archive = self.base / 'fixture.zip'
        self.target = self.base / 'third_party' / 'dxc'

    def make(self, omit=None):
        entries = {'bin/x64/dxcompiler.dll': b'compiler fixture',
                   'bin/x64/dxil.dll': b'validator fixture',
                   'inc/dxcapi.h': b'header fixture',
                   'LICENSE-LLVM.txt': b'license fixture',
                   'LICENCE-MIT.txt': b'notice fixture',
                   'bin/arm64/dxcompiler.dll': b'wrong architecture',
                   'bin/x64/dxc.exe': b'not shipped',
                   '../outside.txt': b'never extracted'}
        with zipfile.ZipFile(self.archive, 'w') as z:
            for name, data in entries.items():
                if name != omit:
                    z.writestr(name, data)

    def test_pinned_hash_rejects_fixture(self):
        self.make()
        with self.assertRaises(ValueError):
            dxc.provision(self.archive, self.target)
        self.assertFalse(self.target.exists())

    def test_extract_allowlist_and_hash_verification(self):
        self.make()
        with patch.object(dxc, 'SHA', dxc.digest(self.archive)):
            dxc.provision(self.archive, self.target)
            dxc.verify(self.target)
            self.assertFalse((self.target / 'bin/arm64').exists())
            self.assertFalse((self.target / 'bin/x64/dxc.exe').exists())
            self.assertFalse((self.target.parent / 'outside.txt').exists())
            notice = (self.target / 'DXC-NOTICES.txt').read_bytes()
            self.assertIn(b'license fixture', notice)
            self.assertIn(b'notice fixture', notice)
            with self.assertRaises(FileExistsError):
                dxc.provision(self.archive, self.target)
            (self.target / 'bin/x64/dxil.dll').write_bytes(b'changed')
            with self.assertRaises(ValueError):
                dxc.verify(self.target)

    def test_missing_file_is_transactional(self):
        for omit in ('bin/x64/dxcompiler.dll', 'bin/x64/dxil.dll', 'inc/dxcapi.h'):
            with self.subTest(omit=omit):
                self.make(omit)
                with patch.object(dxc, 'SHA', dxc.digest(self.archive)):
                    with self.assertRaises((ValueError, KeyError)):
                        dxc.provision(self.archive, self.target)
                self.assertFalse(self.target.exists())

    def test_corrupt_manifest(self):
        self.make()
        with patch.object(dxc, 'SHA', dxc.digest(self.archive)):
            dxc.provision(self.archive, self.target)
            (self.target / 'manifest.json').write_text('{}', encoding='utf-8')
            with self.assertRaises((ValueError, KeyError)):
                dxc.verify(self.target)

if __name__ == '__main__':
    unittest.main()
