import hashlib
import json
import unittest
import fetch_dxc
from dxc_distribution import check_dxc_bundle, DXC_FILES, DXC_MANIFEST, DXC_PAYLOADS


class DistributionTests(unittest.TestCase):
    def bundle(self):
        files = {name: name.encode() for name in DXC_PAYLOADS}
        manifest = {'tag': fetch_dxc.TAG, 'archive_sha256': fetch_dxc.SHA,
                    'files': {original: hashlib.sha256(files[name]).hexdigest()
                              for name, original in DXC_PAYLOADS.items()}}
        files[DXC_MANIFEST] = json.dumps(manifest).encode()
        return files

    def test_legacy(self):
        self.assertEqual(check_dxc_bundle({'ShaderWall.exe': b'legacy'}), set())

    def test_complete(self):
        self.assertEqual(check_dxc_bundle(self.bundle()), DXC_FILES)

    def test_missing_each_file(self):
        for name in DXC_FILES:
            with self.subTest(name=name):
                files = self.bundle(); del files[name]
                with self.assertRaisesRegex(ValueError, 'Incomplete DXC'):
                    check_dxc_bundle(files)

    def test_tampered_each_payload(self):
        for name in DXC_PAYLOADS:
            with self.subTest(name=name):
                files = self.bundle(); files[name] += b'bad'
                with self.assertRaisesRegex(ValueError, 'hash mismatch'):
                    check_dxc_bundle(files)

    def test_wrong_pin(self):
        files = self.bundle()
        manifest = json.loads(files[DXC_MANIFEST]); manifest['tag'] = 'wrong'
        files[DXC_MANIFEST] = json.dumps(manifest).encode()
        with self.assertRaisesRegex(ValueError, 'identity'):
            check_dxc_bundle(files)


if __name__ == '__main__':
    unittest.main()
