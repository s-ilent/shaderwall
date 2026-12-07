"""Portable unit tests: mock the existing release verifier boundary, not native PE validation."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import candidate_pack as cp
import deployment_integrate as di


class PackageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.base = self.root / 'base.zip'
        self.build = self.root / 'bin'
        self.build.mkdir()
        self.out = self.root / 'candidate.zip'
        exes = {'ShaderWall.exe': 3, 'ShaderWall.scr': 2, 'ShaderWallSettings.exe': 2, 'ShaderWallStartup.exe': 2}
        # The real repo release_pack.verify and pe_info remain the authoritative boundary.
        # These synthetic products are not Windows PE files.
        self.rp = types.SimpleNamespace(EXES=exes, verify=lambda p: cp.read_zip(p)[2],
            pe_info=lambda b, n: {'machine': 'x64', 'subsystem': n, 'normal_imports': ['d3d12.dll'] if b.startswith(b'D12') else ['d3d11.dll']})
        self.mods = patch.dict(sys.modules, {'release_pack': self.rp})
        self.mods.start()
        self.addCleanup(self.mods.stop)
        self.meta = {'schema': 2, 'variant': 'runtime', 'version': '0.18.0'}
        self.files = {**{n: ('D11:' + n).encode() for n in exes}, 'defaults.toml': b'source', 'shaders/aurora.hlsl': b'wallpaper', 'LICENSE': b'license'}
        cp.write_zip(self.base, 'ShaderWall-0.18.0-win-x64', self.files, self.meta)
        for mapping in cp.BACKENDS.values():
            for name in mapping.values():
                (self.build / name).write_bytes(('D12:' + name).encode())
        self.archive = self.root / 'dxc.zip'
        self.dlls = {'dxcompiler.dll': b'compiler', 'dxil.dll': b'validator'}
        notice = b'\n===== LICENSE.TXT =====\nlicense\n'
        with zipfile.ZipFile(self.archive, 'w') as z:
            for n, b in self.dlls.items(): z.writestr('bin/x64/' + n, b)
            z.writestr('LICENSE.TXT', b'license')
        self.fd = types.SimpleNamespace(TAG='test', SHA=cp.file_sha(self.archive), digest=cp.file_sha)
        self.dxcmod = patch.dict(sys.modules, {'fetch_dxc': self.fd})
        self.dxcmod.start()
        self.addCleanup(self.dxcmod.stop)
        for n, b in self.dlls.items(): (self.build / n).write_bytes(b)
        (self.build / 'DXC-NOTICES.txt').write_bytes(notice)
        (self.build / 'DXC-manifest.json').write_text(json.dumps({'tag': self.fd.TAG, 'archive_sha256': self.fd.SHA,
            'files': {**{'bin/x64/' + n: cp.sha(b) for n, b in self.dlls.items()}, 'DXC-NOTICES.txt': cp.sha(notice)}}))

    def create(self, backend='d3d12-dxbc', archive=None):
        return cp.create(self.base, self.build, backend, self.out, archive)

    def tamper(self, mutate):
        root, files, meta = cp.read_zip(self.out)
        mutate(files, meta)
        self.out.unlink()
        cp.write_zip(self.out, root, files, meta)

    def test_dxbc(self):
        before = cp.file_sha(self.base)
        m = self.create()
        self.assertEqual(m, cp.verify(self.base, self.out))
        self.assertEqual(cp.file_sha(self.base), before)
        self.assertEqual(m['rollback_sha256'], before)
        _, files, _ = cp.read_zip(self.out)
        self.assertEqual(set(files), set(self.files))
        self.assertEqual(files['ShaderWall.exe'], (self.build / 'ShaderWallD3D12.exe').read_bytes())
        self.assertEqual(files['ShaderWallStartup.exe'], self.files['ShaderWallStartup.exe'])

    def test_deterministic(self):
        self.create()
        other = self.root / 'other.zip'
        cp.create(self.base, self.build, 'd3d12-dxbc', other)
        self.assertEqual(cp.file_sha(other), cp.file_sha(self.out))

    def test_dxil(self):
        m = self.create('d3d12-dxil', self.archive)
        self.assertEqual(m['dxc']['archive_sha256'], self.fd.SHA)
        self.assertEqual(cp.verify(self.base, self.out, self.archive), m)
        self.assertEqual(set(cp.read_zip(self.out)[1]) - set(self.files), cp.DXC_FILES)

    def test_missing_archive(self):
        with self.assertRaises(ValueError): self.create('d3d12-dxil')
        self.assertFalse(self.out.exists())

    def test_wrong_archive(self):
        self.archive.write_bytes(b'not official')
        with self.assertRaises(ValueError): self.create('d3d12-dxil', self.archive)

    def test_dll_and_manifest_tampering(self):
        target = self.build / 'dxil.dll'
        target.write_bytes(b'wrong')
        manifest = self.build / 'DXC-manifest.json'
        m = json.loads(manifest.read_text()); m['files']['bin/x64/dxil.dll'] = cp.sha(b'wrong')
        manifest.write_text(json.dumps(m))
        with self.assertRaisesRegex(ValueError, 'pinned archive'): self.create('d3d12-dxil', self.archive)

    def test_missing_product(self):
        (self.build / 'ShaderWallD3D12.scr').unlink()
        with self.assertRaises(ValueError): self.create()
        self.assertFalse(self.out.exists())

    def test_mixed_products(self):
        (self.build / 'ShaderWallD3D12.scr').write_bytes(self.files['ShaderWall.scr'])
        with self.assertRaisesRegex(ValueError, 'unchanged D3D11'): self.create()

    def test_not_d3d12(self):
        (self.build / 'ShaderWallD3D12.scr').write_bytes(b'wrong binary')
        with self.assertRaisesRegex(ValueError, 'lacks D3D12'): self.create()

    def test_unexpected_dll(self):
        self.create()
        self.tamper(lambda f, m: f.update({'dxil.dll': b'unexpected'}))
        with self.assertRaisesRegex(ValueError, 'allowlist'): cp.verify(self.base, self.out)

    def test_modified_shader(self):
        self.create()
        self.tamper(lambda f, m: f.update({'shaders/aurora.hlsl': b'changed'}))
        with self.assertRaisesRegex(ValueError, 'Unexpected change'): cp.verify(self.base, self.out)

    def test_modified_manifest(self):
        self.create()
        self.tamper(lambda f, m: m.update({'status': 'released'}))
        with self.assertRaisesRegex(ValueError, 'manifest mismatch'): cp.verify(self.base, self.out)

    def test_no_overwrite(self):
        self.create()
        before = cp.file_sha(self.out)
        with self.assertRaises(FileExistsError): self.create()
        self.assertEqual(cp.file_sha(self.out), before)

    def test_paths(self):
        for n in ('../x', '/x', 'x\\y', 'x:stream', 'CON.txt', 'a/COM1', 'foo.', 'a//b'):
            self.assertFalse(cp.safe_name(n), n)
        self.assertTrue(cp.safe_name('shaders/aurora.hlsl'))
        with zipfile.ZipFile(self.out, 'w') as z:
            z.writestr('root/FILE', b'a'); z.writestr('root/file', b'b')
        with self.assertRaisesRegex(ValueError, 'duplicate'): cp.read_zip(self.out)


class IntegrationTests(unittest.TestCase):
    def test_main(self):
        source = '#include "d3d12_single.h"\n        if (swmulti_win::requested(argc, argv)) return 0;\n'
        self.assertIn('sw12::backend_check()', di.main_source(source))
        with self.assertRaises(ValueError): di.main_source(source.replace('requested', 'changed'))

    def test_editor(self):
        source = '#include "embedded_preview.h"\nstart.launch(dir/native_engine_name, a);\nstart.launch(dir / native_engine_name, b);\nlaunch(dir / experimental_saver_name, c);\n'
        transformed = di.editor(source)
        self.assertEqual(transformed.count('swdeploy::sibling'), 3)
        with self.assertRaises(ValueError): di.editor(source.replace('experimental_saver_name', 'other'))

    def test_build(self):
        self.assertIn('deployment_names_test.exe', di.build('    if (d3d12_probe) {\n    }\n'))
        with self.assertRaises(ValueError): di.build('missing')

    def test_saver(self):
        source = '#include "renderer.h"\n        if (!fs::is_regular_file(editor)) editor = shader_source::executable_dir() / L"ShaderWallSettingsD3D12.exe";\n'
        self.assertIn('L"ShaderWallSettings.exe"', di.saver(source))

if __name__ == '__main__': unittest.main()
