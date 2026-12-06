"""Windows CLI integration tests; no renderer, desktop capture, or foreground changes."""
import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import tomllib
import json

EXE = Path(__file__).resolve().parents[1] / 'build' / 'bin' / 'ShaderWall.exe'

@unittest.skipUnless(os.name == 'nt', 'Windows-only integration')
class SettingsCLI(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='shaderwall-settings-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.config = self.root / 'profile.toml'
        self.shader = self.root / 'space \u661f = #.hlsl'
        self.shader.write_text('void mainImage(out float4 c,float2 p){c=float4(0,0,0,1);}', encoding='utf-8')
    def run_cli(self, *args, success=True):
        p = subprocess.run([str(EXE), *map(str,args)], cwd=self.root,
                           capture_output=True, timeout=15)
        if success:
            self.assertEqual(p.returncode,0,repr(p.stdout+p.stderr))
        else:
            self.assertNotEqual(p.returncode,0,repr(p.stdout+p.stderr))
        return p
    def print_config(self,*args):
        result = self.run_cli('--config',self.config,'--print-settings',*args)
        return tomllib.loads(result.stdout.decode('utf-8'))
    def test_save_and_overrides(self):
        self.run_cli('--config',self.config,'--shader',self.shader,'--fps','17.5','--scale','.375',
                     '--hdr','--no-pause','--no-recovery','--save-settings')
        original=self.config.read_bytes()
        d=self.print_config()
        self.assertEqual(d['shader'],str(self.shader));self.assertEqual(float(d['fps']),17.5)
        self.assertEqual(float(d['scale']),.375);self.assertEqual(d['hdr'],True)
        self.assertEqual(d['pause'],False);self.assertEqual(d['recovery'],False)
        d=self.print_config('--fps',30,'--sdr','--pause','--recover')
        self.assertEqual(float(d['fps']),30);self.assertEqual(d['hdr'],False)
        self.assertEqual(d['pause'],True);self.assertEqual(d['recovery'],True)
        self.assertEqual(self.config.read_bytes(),original)
        self.run_cli('--config',self.config,'--fps',25,'--save-settings')
        self.assertEqual(float(self.print_config()['fps']),25)
        self.assertFalse(list(self.root.glob('*.tmp')))
    def test_performance_settings(self):
        self.run_cli('--config',self.config,'--pause-apps','Game.exe;Other Game.exe','--no-pause-fullscreen','--no-pause-gpu','--gpu-budget','50','--save-settings')
        d=self.print_config();self.assertEqual(d['pause_apps'],['Game.exe','Other Game.exe']);self.assertEqual(d['pause_fullscreen'],False);self.assertEqual(d['pause_gpu'],False);self.assertEqual(float(d['gpu_budget']),50)
        original=self.config.read_bytes();d=self.print_config('--pause-apps','','--pause-fullscreen','--pause-gpu','--gpu-budget','0');self.assertEqual(d['pause_apps'],[]);self.assertEqual(d['pause_fullscreen'],True);self.assertEqual(d['pause_gpu'],True);self.assertEqual(float(d['gpu_budget']),0);self.assertEqual(self.config.read_bytes(),original)
        self.run_cli('--config',self.config,'--gpu-budget','1001','--print-settings',success=False)
        profile=self.root/'multi.toml';self.run_cli('--multi','--config',profile,'--pause-apps','Game.exe','--gpu-budget','25','--save-settings')
        result=self.run_cli('--multi','--config',profile,'--print-settings').stdout.decode('utf-8');self.assertEqual(tomllib.loads(result)['defaults']['gpu_budget'],25);self.assertEqual(tomllib.loads(result)['defaults']['pause_apps'],['Game.exe'])

    def test_hdr_preference(self):
        for mode in ((), ('--multi',)):
            for flags, expected in (((), 'true'), (('--sdr',), 'false'), (('--hdr',), 'true')):
                text = self.run_cli(*mode, '--no-config', '--print-settings', *flags).stdout.decode('utf-8')
                # The CLI writes through stdout, which translates to CRLF on Windows.
                self.assertEqual((tomllib.loads(text)['defaults'] if mode else tomllib.loads(text))['hdr'], expected == 'true')

    def test_sdr_precision(self):
        for mode in ((), ('--multi',)):
            for flag, value in (('--high-precision-sdr', 'true'), ('--standard-sdr', 'false')):
                text = self.run_cli(*mode, '--no-config', '--print-settings', flag).stdout.decode('utf-8')
                self.assertEqual((tomllib.loads(text)['defaults'] if mode else tomllib.loads(text))['high_precision_sdr'], value == 'true')

    def test_hdr_transport(self):
        for mode in ((), ('--multi',)):
            for flag, value in (('--packed-hdr', 'true'), ('--fp16-hdr', 'false')):
                text = self.run_cli(*mode, '--no-config', '--print-settings', flag).stdout.decode('utf-8')
                self.assertEqual((tomllib.loads(text)['defaults'] if mode else tomllib.loads(text))['packed_hdr'], value == 'true')

    def test_relative_shader(self):
        folder=self.root/'settings';folder.mkdir();self.config=folder/'profile.toml'
        self.config.write_text('version=1\nshader='+json.dumps('../'+self.shader.name,ensure_ascii=False)+'\n',encoding='utf-8')
        self.assertEqual(Path(self.print_config()['shader']),self.shader)
    def test_invalid_and_missing(self):
        self.run_cli('--config',self.config,'--print-settings',success=False)
        self.config.write_bytes(b'version=1\nfps=nan\n');original=self.config.read_bytes()
        self.run_cli('--config',self.config,'--save-settings',success=False)
        self.assertEqual(self.config.read_bytes(),original)
        self.run_cli('--no-config','--print-settings')
        self.run_cli('--no-config','--config',self.config,'--print-settings',success=False)
    def test_argument_validation(self):
        for mode in ((), ('--multi',)):
            for option, operand in (('--fps', ' 20'), ('--fps', '0x1p4'),
                                    ('--scale', 'nan'), ('--monitor', ''),
                                    ('--shader', '--sdr'), ('--shader', ''),
                                    ('--seconds', '999999999999999999999')):
                with self.subTest(mode=mode, option=option, operand=operand):
                    self.run_cli(*mode, '--no-config', '--print-settings',
                                 option, operand, success=False)
            self.run_cli(*mode, '--no-config', '--print-settings', '--list', success=False)
            self.run_cli(*mode, '--no-config', '--print-settings', '--pause-apps', '')
        self.run_cli('--config', '--save-settings', success=False)
        self.run_cli('--multi', '--config', self.config, '--list', '--save-settings', success=False)
        self.assertFalse(self.config.exists())

    def test_failed_replace_retains_file(self):
        self.run_cli('--config',self.config,'--shader',self.shader,'--save-settings')
        original=self.config.read_bytes()
        k=ctypes.WinDLL('kernel32',use_last_error=True)
        k.CreateFileW.argtypes=[wintypes.LPCWSTR,wintypes.DWORD,wintypes.DWORD,ctypes.c_void_p,wintypes.DWORD,wintypes.DWORD,wintypes.HANDLE]
        k.CreateFileW.restype=wintypes.HANDLE
        k.CloseHandle.argtypes=[wintypes.HANDLE];k.CloseHandle.restype=wintypes.BOOL
        # Read/write sharing, intentionally omit FILE_SHARE_DELETE to block atomic replacement.
        h=k.CreateFileW(str(self.config),0x80000000,3,None,3,0x80,None)
        self.assertNotEqual(h,ctypes.c_void_p(-1).value)
        try:
            self.run_cli('--config',self.config,'--fps',21,'--save-settings',success=False)
        finally:
            k.CloseHandle(h)
        self.assertEqual(self.config.read_bytes(),original)
        self.assertFalse(list(self.root.glob('*.tmp')))
    def test_saved_default_remains_dynamic(self):
        # The shipped catalogue, not the executable, decides the built-in default.
        catalog = tomllib.loads((EXE.parent / 'defaults.toml').read_text(encoding='utf-8'))
        default_file = next(e['file'] for e in catalog['bundled'] if e['id'] == catalog['default']['hdr'])
        sdr_file = next(e['file'] for e in catalog['bundled'] if e['id'] == catalog['default']['sdr'])
        self.run_cli('--config',self.config,'--save-settings')
        self.assertEqual(tomllib.loads(self.config.read_text(encoding='utf-8'))['shader'],'')
        self.assertEqual(Path(self.print_config('--hdr')['shader']).name,default_file)
        self.assertEqual(Path(self.print_config('--sdr')['shader']).name,sdr_file)
    def test_bundled_reference_survives_save(self):
        # A bundled assignment stores the catalogue id, not an install path, so a
        # bundled update reaches the profile without rewriting it.
        catalog = tomllib.loads((EXE.parent / 'defaults.toml').read_text(encoding='utf-8'))
        entry = catalog['bundled'][0]
        self.config.write_text('version=1\nshader=' + json.dumps('bundled:' + entry['id']) + '\n', encoding='utf-8')
        self.run_cli('--config',self.config,'--save-settings')
        self.assertEqual(tomllib.loads(self.config.read_text(encoding='utf-8'))['shader'],'bundled:' + entry['id'])
        # Printing stays a diagnostic: it reports where the id currently resolves.
        self.assertEqual(Path(self.print_config()['shader']).name,entry['file'])
    def test_benchmark_does_not_save(self):
        self.run_cli('--config',self.config,'--shader',self.shader,'--save-settings')
        original=self.config.read_bytes()
        self.run_cli('--config',self.config,'--benchmark','--save-settings',success=False)
        self.assertEqual(self.config.read_bytes(),original)

if __name__=='__main__':
    unittest.main(verbosity=2)
