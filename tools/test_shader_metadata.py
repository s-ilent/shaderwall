#!/usr/bin/env python3
import argparse
from pathlib import Path
import subprocess
import tempfile
import unittest
import struct
import shader_metadata as m

ROOT = Path(__file__).resolve().parents[1]
FIX = ROOT / 'fixtures' / 'swp8-metadata'
NATIVE = None

class MetadataTest(unittest.TestCase):
    def test_roundtrip(self):
        for path in FIX.glob('*.fixture'):
            wire = path.read_text(encoding='utf-8')
            schema = m.parse_wire(wire)
            self.assertEqual(schema.wire, wire)
            self.assertEqual(m.split_source(wire + 'void mainImage(){}')[0], schema)
            if NATIVE:
                with tempfile.TemporaryDirectory() as d:
                    normalized = Path(d)/'wire.fixture'; normalized.write_bytes(wire.encode('utf-8'))
                    self.assertEqual(subprocess.run([NATIVE, '--parse-wire', str(normalized)], check=False).returncode, 0)
        s = m.parse_wire((FIX/'all-types.fixture').read_text(encoding='utf-8'))
        self.assertEqual([p.key for p in s.params], ['gain','count','enabled','mode','tint'])
        self.assertEqual(s.presets['Quartz'], {'gain':.75,'count':4,'enabled':False,'mode':0,'tint':(0,.25,1)})
        self.assertEqual(s.presets['Default'], {})
        self.assertTrue(s.cursor)
    def test_explicit_defaults_are_preserved(self):
        # A written value equal to the authored default is still a written value.
        # A sparse applier treats an absent key as untouched and a present key as
        # an assignment, so dropping these would change what the author declared.
        base='// @shaderwall param float gain .25 0 1 "Gain"\n// @shaderwall param int count 2 0 8 "Count"\n'
        prefix='// @shaderwall '
        s=m.parse_wire(base+prefix+'preset "Explicit" gain .25 count 2\n')
        self.assertEqual(s.presets['Explicit'], {'gain':.25,'count':2})
        s=m.parse_wire(base+prefix+'preset "Mixed" gain .25 count 5\n')
        self.assertEqual(s.presets['Mixed'], {'gain':.25,'count':5})
        s=m.parse_wire(base+prefix+'preset "Empty"\n')
        self.assertEqual(s.presets['Empty'], {})
        # The wire is the declaration text, so it round-trips the explicit values.
        wire=base+prefix+'preset "Explicit" gain .25 count 2\n'
        self.assertEqual(m.parse_wire(wire).wire, wire)
    def test_parity(self):
        base='// @shaderwall param float gain .25 0 1 "Gain"\n'
        prefix='// @shaderwall '
        cases=[('',False),(base,True),(prefix+'cursor\n',True), (base+prefix+'preset "Default"\n',True),
               (base+prefix+'preset "A" gain .75\n',True), (base+prefix+'preset "A" gain .75 gain .8\n',False),
               (base+prefix+'preset "A" noSuchKey .75\n',False), (base+prefix+'preset "A" gain 2\n',False),
               (base+base,False), (base+prefix+'preset "A"\n'+base,False), (base+prefix+'preset "A"\n'+prefix+'preset "A"\n',False),
               (prefix+'cursor\n'+prefix+'cursor\n',False),(prefix+'cursor',False),(prefix+'cursor\r\n',False),
               (prefix+'cursor\nvoid foo() {}\n',False),(prefix+'hdr\n',False),(prefix+'param bool x false "X"\n',True),
               (prefix+'param bool x 1 "X"\n',False),(prefix+'param int x -2147483648 -2147483648 2147483647 "X"\n',True),
               (prefix+'param int x 2147483648 0 2147483647 "X"\n',False),(prefix+'param int x 1e0 0 2 "X"\n',False),
               (prefix+'param int x 1.0 0 2 "X"\n',False),(prefix+'param float x 0x1p0 0 2 "X"\n',False),
               (prefix+'param float x nan 0 2 "X"\n',False),(prefix+'param float x 1e40 0 2 "X"\n',False),
               (prefix+'param enum x 1 "X" "a" "b"\n',True),(prefix+'param enum x 1 "X" "a"\n',False),
               (prefix+'param enum x 0 "X" "a" "a"\n',False),(prefix+'param color x .1 .2 .3 "X"\n',True),
               (prefix+'param color x .1 1.1 .3 "X"\n',False),(prefix+'param float x .5 1 0 "X"\n',False),
               (prefix+'param float x .5 0 1 "bad\\q"\n',False),(prefix+'param float x .5 0 1 "é"\n',True),
               (prefix+'param float x .5 0 1 "a\x7f"\n',False),(prefix+'param float x .5 0 1 "'+ 'a'*97+'"\n',False),
               (prefix+'param float _x .5 0 1 "X"\n',False),(prefix+'param float '+ 'x'*49+' .5 0 1 "X"\n',False),
               (''.join(prefix+f'param float x{i} .5 0 1 "X"\n' for i in range(16)),True),
               (''.join(prefix+f'param float x{i} .5 0 1 "X"\n' for i in range(17)),False),
               (base+''.join(prefix+f'preset "P{i}"\n' for i in range(16)),True),
               (base+''.join(prefix+f'preset "P{i}"\n' for i in range(17)),False),
               (prefix+'cursor\n'+' '*4096,False), (prefix+'param float x +.5 0 1 "X"\n',True)]
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/'wire.txt'
            for wire, ok in cases:
                with self.subTest(wire=wire[:96]):
                    if ok: m.parse_wire(wire)
                    else:
                        with self.assertRaises(ValueError): m.parse_wire(wire)
                    if NATIVE:
                        path.write_bytes(wire.encode('utf-8'))
                        self.assertEqual(subprocess.run([NATIVE,'--parse-wire',str(path)],check=False).returncode, 0 if ok else 2)
    def test_scanner(self):
        x='// @shaderwall hdr\n/* // @shaderwall cursor */\n// @shaderwall param float a .5 0 1 "A"\nvoid mainImage(){}'
        s, stripped=m.split_source(x)
        self.assertEqual(s.params[0].key,'a');self.assertFalse(s.cursor)
        self.assertIn('// @shaderwall hdr',stripped);self.assertNotIn('// @shaderwall param',stripped)
        self.assertEqual(x.count('\n'),stripped.count('\n'))
        for text in ('x\n// @shaderwall cursor','/*x*/ // @shaderwall cursor','/* no end'):
            with self.assertRaises(ValueError): m.split_source(text)
        self.assertTrue(m.split_source('\ufeff// @shaderwall cur\\\nsor\r\n')[0].cursor)
    def test_slots_and_remap(self):
        s=m.parse_wire((FIX/'all-types.fixture').read_text(encoding='utf-8'))
        h=m.glsl_header(s)
        self.assertEqual(h.count('uvec4 swSlot'),5)
        for x in ('binding=10','binding=11','uintBitsToFloat(sw_parameters.swSlot0.x)','int(sw_parameters.swSlot1.x)','uintBitsToFloat(sw_parameters.swSlot4.xyz)','sw_cursor.swCursorSlot.w'):
            self.assertIn(x,h)
        hlsl='cbuffer SWParameters : register(b10) {uint4 sw_parameters_swSlot0 : packoffset(c0);};\ncbuffer SWCursor : register(b11) {uint4 sw_cursor_swCursorSlot : packoffset(c0);};\nTexture2D t : register(t3); SamplerState s : register(s4);'
        out=m.remap_hlsl(hlsl,s)
        self.assertIn('register(b3)',out);self.assertIn('register(b4)',out)
        self.assertIn('register(t3)',out);self.assertIn('register(s4)',out)
        with self.assertRaises(ValueError): m.remap_hlsl(hlsl.replace('SWCursor','Wrong'),s)
        with self.assertRaises(ValueError): m.remap_hlsl(hlsl,m.Schema())
        with self.assertRaises(ValueError): m.remap_hlsl(hlsl+hlsl,s)
        self.assertEqual(m.remap_hlsl('float4 main(){}',s),'float4 main(){}')
    def test_wire(self):
        old=b'SWP7'+struct.pack('<III',0,1,0)+b'pass data'
        self.assertIs(m.add_metadata(old,m.Schema()),old)
        s=m.parse_wire((FIX/'all-types.fixture').read_text(encoding='utf-8'))
        new=m.add_metadata(old,s)
        n,=struct.unpack_from('<I',new,16)
        self.assertEqual(new[:4],b'SWP8');self.assertEqual(new[4:16],old[4:16]);self.assertEqual(new[20:20+n].decode(),s.wire);self.assertEqual(new[20+n:],old[16:])
        with self.assertRaises(ValueError): m.add_metadata(b'SWP6'+old[4:],s)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--native');a=p.parse_args();NATIVE=a.native
    unittest.main(argv=[__file__],verbosity=2)
