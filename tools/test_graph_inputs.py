"""Portable end-to-end orchestration tests. Fake compiler stages are not native validation."""
import contextlib
import copy
import io
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import compile_shader as c
import pack_wallpaper as p
import shader_metadata as m
import corpus_check as corpus

ROOT = Path(__file__).resolve().parents[1]

def fake_dxbc(payload=b'abcd'):
    return b'DXBC' + bytes(16) + struct.pack('<IIII', 1, 44+len(payload), 1, 36) + b'SHDR' + struct.pack('<I', len(payload)) + payload

class GraphInputs(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.obj = json.loads((ROOT/'fixtures'/'graph-inputs.json').read_text(encoding='utf-8'))
    def parse(self, obj=None):
        return p.parse(self.obj if obj is None else obj, {}, self.root, {})
    def test_shared_schema(self):
        assets, passes = self.parse()
        self.assertEqual(assets, [])
        self.assertEqual([i for i, *_ in passes], [0, 4])
        self.assertEqual(passes[0][1], p.Resource(1000,0,2,2))
        schema = p.input_schema(self.obj)
        self.assertEqual(len(schema.params),5)
        self.assertTrue(schema.cursor)
        self.assertEqual(schema.presets['Double'], {'gain':.25,'count':-1,'enabled':False})
        for _, _, _, wrapped in passes:
            self.assertIn(m.glsl_header(schema),wrapped)
            self.assertIn('binding=3) uniform sampler2D iChannel0',wrapped)
            self.assertNotIn('@shaderwall param',wrapped)
        self.assertIn('mainImage(c,gl_FragCoord.xy)',passes[0][3])
        self.assertIn('iResolution.y - gl_FragCoord.y',passes[1][3])
    def test_wire(self):
        a,b=self.parse()
        passes=[(i,s,ch,fake_dxbc()) for i,s,ch,_ in b]
        schema=p.input_schema(self.obj)
        old=p.encode(a,passes)
        data=p.encode(a,passes,False,schema)
        self.assertEqual(old[:4],b'SWP7')
        self.assertEqual(p.encode(a,passes,False,m.Schema()),old)
        self.assertEqual(data[:4],b'SWP8')
        n,=struct.unpack_from('<I',data,16)
        self.assertEqual(data[20:20+n].decode(),schema.wire)
        self.assertEqual(data[20+n:],old[16:])
        self.assertEqual(data[4:16],old[4:16])
        with patch.object(p,'MAX_PACKAGE',len(data)-1), self.assertRaises(ValueError):
            p.encode(a,passes,False,schema)
    def test_scope_and_raw_rejection(self):
        for decl in ('// @shaderwall cursor\n','// @shaderwall param float x .5 0 1 "X"\n','// @shaderwall preset "A"\n'):
            obj=copy.deepcopy(self.obj);obj['renderpass'][0]['code']=decl+obj['renderpass'][0]['code']
            with self.subTest(decl=decl),self.assertRaises(ValueError): self.parse(obj)
        obj=copy.deepcopy(self.obj);obj['renderpass'].append({'type':'common','code':'// @shaderwall cursor\n'})
        with self.assertRaises(ValueError): self.parse(obj)
        with self.assertRaisesRegex(ValueError,'SWP8'): c.wrap(self.obj['renderpass'][1]['code'],'glsl')
        for bad in ({}, {'renderpass':[]}, {'renderpass':[{'type':'image'}]}):
            with self.assertRaises(ValueError): p.input_schema(bad)
    def test_remap_and_cache(self):
        schema=p.input_schema(self.obj)
        _, passes=self.parse()
        wrapped=passes[0][3]
        tools=[self.root/f'tool{i}' for i in range(3)]
        for t in tools: t.write_bytes(b'fake tool')
        metadata=c.compiler_metadata(tools)
        calls=[]
        def runner(args,cwd):
            calls.append(args[0])
            if args[0]==tools[0]: args[args.index('-o')+1].write_bytes(b'spv')
            elif args[0]==tools[1]:
                args[args.index('--output')+1].write_text('cbuffer SWParameters : register(b10) { uint4 sw_parameters_swSlot0 : packoffset(c0); };\ncbuffer SWCursor : register(b11) { uint4 sw_cursor_swCursorSlot : packoffset(c0); };\nTexture2D t : register(t3); SamplerState s : register(s3);')
            else:
                h=args[args.index('--input')+1].read_text()
                self.assertEqual(args[args.index('--profile')+1],'ps_5_0')
                self.assertIn('register(b3)',h);self.assertIn('register(b4)',h)
                self.assertNotIn('register(b10)',h);self.assertNotIn('register(b11)',h)
                self.assertIn('register(t3)',h);self.assertIn('register(s3)',h)
                args[args.index('--output')+1].write_bytes(fake_dxbc())
        cache=self.root/'cache'
        with contextlib.redirect_stdout(io.StringIO()):
            a=c.compile_bytes(wrapped,cache,tools,runner=runner,metadata=metadata,input_schema=schema)
            b=c.compile_bytes(wrapped,cache,tools,runner=runner,metadata=metadata,input_schema=schema)
            self.assertEqual(a,b);self.assertEqual(len(calls),3)
            other=m.parse_wire(schema.wire.replace('gain .125','gain .25',1))
            self.assertEqual(m.glsl_header(schema),m.glsl_header(other))
            changed=c.compile_bytes(wrapped,cache,tools,runner=runner,metadata=metadata,input_schema=other)
            self.assertNotEqual(a[0],changed[0]);self.assertEqual(len(calls),6)
    def test_packer_cli(self):
        source=self.root/'graph.json';source.write_text(json.dumps(self.obj))
        output=self.root/'out.swp'
        tools=[self.root/f'tool{i}' for i in range(3)]
        for t in tools:t.write_bytes(b'fake tool')
        schemas=[]
        def compile_bytes(wrapped,cache,chosen,*,metadata,input_schema):
            schemas.append(input_schema.wire)
            self.assertIn(m.glsl_header(input_schema),wrapped)
            return 'fake',fake_dxbc()
        with patch('sys.argv',['pack_wallpaper.py',str(source),'-o',str(output),'--no-cache']), patch.object(c,'resolve',side_effect=tools), patch.object(c,'compile_bytes',side_effect=compile_bytes), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(p.main(),0)
        self.assertEqual(schemas,[p.input_schema(self.obj).wire]*2)
        self.assertEqual(output.read_bytes()[:4],b'SWP8')
    def test_corpus_schema(self):
        source=self.root/'standalone.glsl'
        source.write_text('// @shaderwall param float a .5 0 1 "A"\nvoid mainImage(out vec4 c,vec2 p){c=vec4(swParam_a);}')
        kind,assets,passes,_,_,hdr,schema=corpus.inspect(source)
        self.assertEqual(kind,'graph');self.assertEqual(assets,[]);self.assertFalse(hdr)
        self.assertEqual(len(passes),1);self.assertEqual(len(schema.params),1)
        self.assertIn('swParam_a',passes[0][3])

if __name__=='__main__':unittest.main(verbosity=2)
