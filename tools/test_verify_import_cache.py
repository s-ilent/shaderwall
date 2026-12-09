"""Verification import cache identity and record integrity regressions."""
import contextlib
import io
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

try:
    import compile_shader as compiler
except ModuleNotFoundError as exc:
    if exc.name != 'compile_shader':
        raise
    compiler = None


def dxbc(payload=b'abcd'):
    return b'DXBC'+bytes(16)+struct.pack('<IIII',1,48,1,36)+b'SHDR'+struct.pack('<I',4)+payload


@unittest.skipIf(compiler is None, 'Requires transformed tools/compile_shader.py')
class ImportCacheTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root=Path(self.tmp.name)
        self.tools=[self.root/name for name in ('glslang.exe','spirv-cross.exe','ShaderWallCompile.exe')]
        for path in self.tools:path.write_bytes(b'fake compiler')
        self.dll=self.root/'d3dcompiler_47.dll';self.dll.write_bytes(b'fxc version one')
        self.cache=self.root/'cache';self.calls=[]
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))
        self.enterContext(patch.dict(os.environ,{'SHADERWALL_VERIFY_COMPILER_CONTEXT':'test-context'}))

    def run_compiler(self,args,cwd):
        self.calls.append(args)
        if args[0]==self.tools[0]:args[args.index('-o')+1].write_bytes(b'spv')
        elif args[0]==self.tools[1]:args[args.index('--output')+1].write_text('hlsl')
        else:args[args.index('--output')+1].write_bytes(dxbc())

    def compile(self, source='wrapped source'):
        return compiler.compile_bytes(source,self.cache,self.tools,runner=self.run_compiler)

    def test_actual_adjacent_dll_content_invalidation(self):
        key,_=self.compile();self.assertEqual(self.compile()[0],key);self.assertEqual(len(self.calls),3)
        stamp=self.dll.stat()
        self.dll.write_bytes(b'fxc version two')
        os.utime(self.dll,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
        self.assertNotEqual(self.compile()[0],key);self.assertEqual(len(self.calls),6)

    def test_valid_looking_corrupt_payload_and_torn_sidecar(self):
        key,_=self.compile();entry=self.cache/(key+'.dxbc')
        entry.write_bytes(dxbc(b'wxyz'))
        self.assertTrue(compiler.valid_dxbc(entry.read_bytes()))
        self.assertEqual(self.compile()[1],dxbc());self.assertEqual(len(self.calls),6)
        entry.with_suffix('.dxbc.sha256').unlink()
        self.assertEqual(self.compile()[1],dxbc());self.assertEqual(len(self.calls),9)

    def test_swapped_pair_from_another_key_is_rejected(self):
        a,_=self.compile('first');b,_=self.compile('second')
        first=self.cache/(a+'.dxbc');second=self.cache/(b+'.dxbc')
        first.write_bytes(second.read_bytes())
        first.with_suffix('.dxbc.sha256').write_bytes(second.with_suffix('.dxbc.sha256').read_bytes())
        self.compile('first')
        self.assertEqual(len(self.calls),9)

    def test_environment_and_wrapped_source_change(self):
        key,_=self.compile()
        self.assertNotEqual(self.compile('different wrapper')[0],key)
        with patch.dict(os.environ,{'SHADERWALL_VERIFY_COMPILER_CONTEXT':'other-context'}):
            self.assertNotEqual(self.compile()[0],key)
        self.assertEqual(len(self.calls),9)

    def test_cold_default_cache_is_disabled(self):
        with patch.dict(os.environ,{'SHADERWALL_VERIFY_IMPORT_CACHE_MODE':'cold'}):
            self.assertIsNone(compiler.default_cache())

    def test_failed_compiler_does_not_publish(self):
        def fail(args,cwd):raise ValueError('intentional compile failure')
        for _ in range(2):
            with self.assertRaises(ValueError):
                compiler.compile_bytes('invalid',self.cache,self.tools,runner=fail)
        self.assertFalse(self.cache.exists())


if __name__=='__main__':unittest.main()
