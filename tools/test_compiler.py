"""Portable unit tests. Fake compiler stages check orchestration, not shader validity."""
import contextlib
import io
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import compile_shader as c

ROOT = Path(__file__).resolve().parents[1]
SIMPLE = 'void mainImage(out vec4 c, in vec2 p) { c=vec4(p/iResolution.xy,0.,1.); }'

def fake_dxbc(payload=b'abcd'):
    # Structurally plausible container, NOT executable bytecode.
    return b'DXBC' + bytes(16) + struct.pack('<IIII', 1, 44+len(payload), 1, 36) + b'SHDR' + struct.pack('<I', len(payload)) + payload

class CompilerTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='shader wall test ')
        self.addCleanup(self.tmp.cleanup)
        self.d = Path(self.tmp.name)
        self.tools = [self.d / n for n in ('glslang fake', 'cross fake', 'compiler fake')]
        for i,p in enumerate(self.tools): p.write_text(str(i))
        self.out = self.d/'out.dxbc'; self.cache = self.d/'cache'; self.calls=[]
    def runner(self, args, cwd):
        self.calls.append(args)
        if args[0] == self.tools[0]:
            self.assertIn('#version 450', args[-1].read_text()); args[args.index('-o')+1].write_bytes(b'fake spv')
        elif args[0] == self.tools[1]:
            self.assertEqual(args[1].read_bytes(), b'fake spv'); args[args.index('--output')+1].write_text('fake hlsl')
        else:
            # ShaderWallCompile: --input HLSL --output DXBC --profile ps_5_0
            self.assertEqual(args[args.index('--input')+1].read_text(), 'fake hlsl')
            self.assertEqual(args[args.index('--profile')+1], 'ps_5_0')
            args[args.index('--output')+1].write_bytes(fake_dxbc())
    def compile(self, wrapped=None, **kw):
        with contextlib.redirect_stdout(io.StringIO()):
            return c.compile_source(wrapped or c.wrap(SIMPLE,'glsl'), self.out, self.cache, self.tools, runner=self.runner, **kw)
    def test_wrapper(self):
        w=c.wrap(SIMPLE,'glsl');self.assertTrue(w.startswith('#version 450')); self.assertIn('iResolution.y - gl_FragCoord.y',w);self.assertIn('floatBitsToUint',w);self.assertIn('binding=1',w);self.assertIn('binding=7',w);self.assertIn('#define iDisplay (sw_display.info)',w)
    def test_json_matches_source(self):
        self.assertEqual(c.wrap((ROOT/'shaders/aurora.json').read_text(),'json'),c.wrap((ROOT/'shaders/aurora.glsl').read_text(),'glsl'))
    def test_common_order(self):
        obj={'Shader':{'renderpass':[{'type':'image','code':SIMPLE},{'type':'common','code':'float helper(){return 1.;}'}]}}
        w=c.wrap(json.dumps(obj),'json');self.assertLess(w.index('float helper'),w.index('void mainImage'))
    def test_single_list(self):
        self.assertIn(SIMPLE,c.wrap(json.dumps([{'renderpass':[{'type':'image','code':SIMPLE}]}]),'json'))
    def test_bad_json(self):
        for x in ('{}','[]','{"renderpass": []}', '{', '{"renderpass":[null]}'):
            with self.subTest(x=x),self.assertRaises(ValueError):c.wrap(x,'json')
    def test_unsupported_passes(self):
        for typ in ('buffer','sound','cubemap','image'):
            obj={'renderpass':[{'type':'image','code':SIMPLE},{'type':typ,'code':SIMPLE}]}
            with self.subTest(typ=typ),self.assertRaises(ValueError):c.wrap(json.dumps(obj),'json')
    def test_unsupported_inputs(self):
        with self.assertRaises(ValueError):c.wrap(json.dumps({'renderpass':[{'type':'image','code':SIMPLE,'inputs':[{'channel':0}]}]}),'json')
    def test_unsupported_directives(self):
        for x in ('#include "file"','#version 300 es','#extension GL_GOOGLE_include_directive : enable','texture(iChannel0,vec2(0))'):
            with self.subTest(x=x),self.assertRaises(ValueError):c.wrap(x+'\n'+SIMPLE,'glsl')
        self.assertIn(SIMPLE,c.wrap('// #include "file"\n'+SIMPLE,'glsl'))
    def test_dxbc_validation(self):
        self.assertTrue(c.valid_dxbc(fake_dxbc())); self.assertFalse(c.valid_dxbc(b'DXBC'));self.assertFalse(c.valid_dxbc(fake_dxbc()[:-1]));self.assertFalse(c.valid_dxbc(b'XXXX'+fake_dxbc()[4:]))
    def test_cache_hit(self):
        key=self.compile();self.assertEqual(len(self.calls),3);self.out.unlink();self.assertEqual(key,self.compile());self.assertEqual(len(self.calls),3);self.assertEqual(self.out.read_bytes(),fake_dxbc())
    def test_source_change_invalidates(self):
        k=self.compile();self.assertNotEqual(k,self.compile(c.wrap(SIMPLE+'\n// changed','glsl')));self.assertEqual(len(self.calls),6)
    def test_tool_change_invalidates(self):
        k=self.compile();self.tools[1].write_text('new binary');self.assertNotEqual(k,self.compile());self.assertEqual(len(self.calls),6)
    def test_corrupt_cache_rebuilds(self):
        k=self.compile();(self.cache/(k+'.dxbc')).write_bytes(b'broken');self.compile();self.assertEqual(len(self.calls),6)
    def test_failed_compile_preserves_output(self):
        self.out.write_bytes(b'previous')
        def fail(*args):raise ValueError('synthetic failure')
        with self.assertRaises(ValueError):c.compile_source(c.wrap(SIMPLE,'glsl'), self.out,self.cache,self.tools,runner=fail)
        self.assertEqual(self.out.read_bytes(),b'previous');self.assertFalse(self.cache.exists())
    def test_translate_only(self):
        self.compile(translate_only=True);self.assertEqual(len(self.calls),2);self.assertEqual(self.out.read_text(),'fake hlsl')
    def test_no_cache(self):
        with contextlib.redirect_stdout(io.StringIO()):
            for _ in range(2):c.compile_source(c.wrap(SIMPLE,'glsl'), self.out,None,self.tools,runner=self.runner)
        self.assertEqual(len(self.calls),6);self.assertFalse(self.cache.exists())
    def test_atomic_write(self):
        c.atomic_write(self.out,b'first');c.atomic_write(self.out,b'second');self.assertEqual(self.out.read_bytes(),b'second');self.assertFalse(list(self.d.glob('.shaderwall-*')))
    def test_bounded_source(self):
        source = self.d / 'source.glsl'
        source.write_bytes(b'\xef\xbb\xbfline1\r\nline2\rline3')
        self.assertEqual(c.read_source(source), 'line1\nline2\nline3')
        self.assertEqual(c.read_bounded(source, source.stat().st_size), source.read_bytes())
        with self.assertRaises(ValueError):
            c.read_bounded(source, source.stat().st_size - 1)

    def test_oversized_cache_rebuilds(self):
        key = self.compile()
        entry = self.cache / (key + '.dxbc')
        entry.write_bytes(b'x' * 128)
        with patch.object(c, 'MAX_DXBC', 64):
            self.assertEqual(self.compile(), key)
        self.assertEqual(len(self.calls), 6)
        self.assertEqual(entry.read_bytes(), fake_dxbc())

    def test_oversized_output_preserves_previous(self):
        self.out.write_bytes(b'previous')
        with patch.object(c, 'MAX_DXBC', 32), self.assertRaises(ValueError):
            self.compile()
        self.assertEqual(self.out.read_bytes(), b'previous')
        self.assertFalse(self.cache.exists())

    def test_in_memory_compilation(self):
        wrapped = c.wrap(SIMPLE, 'glsl')
        metadata = c.compiler_metadata(self.tools)
        with contextlib.redirect_stdout(io.StringIO()):
            key, data = c.compile_bytes(wrapped, self.cache, self.tools, runner=self.runner, metadata=metadata)
        self.assertFalse(self.out.exists())
        self.assertEqual(data, fake_dxbc())
        self.assertEqual(key, self.compile(wrapped))
        self.assertEqual(len(self.calls), 3)
        self.assertEqual(self.out.read_bytes(), data)

    def test_atomic_replace_failure_cleans_temp(self):
        self.out.write_bytes(b'previous')
        with patch.object(c.os, 'replace', side_effect=OSError('synthetic failure')), self.assertRaises(OSError):
            c.atomic_write(self.out, b'replacement')
        self.assertEqual(self.out.read_bytes(), b'previous')
        self.assertFalse(list(self.d.glob('.shaderwall-*')))

    def test_atomic_close_failure_cleans_temp(self):
        self.out.write_bytes(b'previous')
        original = c.tempfile.NamedTemporaryFile

        @contextlib.contextmanager
        def fail_close(*args, **kwargs):
            with original(*args, **kwargs) as f:
                yield f
            raise OSError('synthetic close failure')

        with patch.object(c.tempfile, 'NamedTemporaryFile', fail_close), self.assertRaises(OSError):
            c.atomic_write(self.out, b'replacement')
        self.assertEqual(self.out.read_bytes(), b'previous')
        self.assertFalse(list(self.d.glob('.shaderwall-*')))

    def test_cache_unavailable_does_not_abort_compile(self):
        # A file in place of the cache directory reliably produces an OSError.
        self.cache.write_bytes(b'not a directory')
        with contextlib.redirect_stderr(io.StringIO()) as log:
            self.compile()
        self.assertEqual(self.out.read_bytes(), fake_dxbc())
        self.assertEqual(len(self.calls), 3)
        self.assertIn('cache write unavailable', log.getvalue())
        self.assertEqual(self.cache.read_bytes(), b'not a directory')

    def test_cache_write_failure_does_not_abort_compile(self):
        original = c.atomic_write
        def write(path, data):
            if path.parent == self.cache:
                raise PermissionError('synthetic cache lock')
            return original(path, data)
        with patch.object(c, 'atomic_write', side_effect=write), contextlib.redirect_stderr(io.StringIO()) as log:
            self.compile()
        self.assertEqual(self.out.read_bytes(), fake_dxbc())
        self.assertIn('cache write unavailable', log.getvalue())

    def test_requested_output_failure_still_fails(self):
        self.out.mkdir()
        with self.assertRaises(OSError):
            self.compile()
        self.assertTrue(self.out.is_dir())

    def test_nested_json_rejected(self):
        with self.assertRaisesRegex(ValueError, 'JSON nesting'):
            c.wrap('[' * 10000 + ']' * 10000, 'json')

    def test_missing_tool(self):
        with self.assertRaises(ValueError):c.resolve('nonexistent-shaderwall-test-tool',None)

if __name__=='__main__':unittest.main(verbosity=2)
