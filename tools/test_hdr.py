"""Portable HDR wrapper, package and cache tests (not real GPU execution)."""
import json
from pathlib import Path
import unittest
import compile_shader as c
import pack_wallpaper as p
from test_compiler import fake_dxbc, CompilerTests
ROOT=Path(__file__).resolve().parents[1]
SOURCE=(ROOT/'shaders/hdr-abi.glsl').read_text()
SDR=SOURCE.split('\n',1)[1]
class HDRTests(unittest.TestCase):
    def test_single_pass_hdr(self):
        s=c.wrap(SOURCE,'glsl')
        self.assertIn(c.HDR_OUTPUT,s)
        self.assertIn('textureLod(swColorLut',s)
        self.assertNotIn('swGT7ToICtCp',s)
        self.assertNotIn('clamp(c.rgb',s)
        self.assertIn('12.5',s)
        self.assertIn('-0.25',s)
    def test_sdr_unchanged(self):
        s=c.wrap(SDR,'glsl')
        self.assertIn(c.SDR_OUTPUT,s)
        self.assertNotIn('swGT7ToICtCp',s)
        self.assertIn('clamp(c.rgb, 0.0, 1.0)',s)
        self.assertEqual(s,c.wrap(SDR,'glsl',False))
    def test_json_equivalence(self):
        obj=json.dumps({'Shader':{'renderpass':[{'type':'image','code':SOURCE}]}})
        self.assertEqual(c.wrap(obj,'json'),c.wrap(SOURCE,'glsl'))
    def test_declarations(self):
        self.assertTrue(c.image_hdr(SOURCE))
        self.assertFalse(c.image_hdr('/* // @shaderwall hdr */\n'+SDR))
        self.assertTrue(c.image_hdr('\ufeff// @shaderwall hdr\r\n'+SDR))
        for source in ('// @shaderwall hdr yes','// @shaderwall unknown','// @shaderwall hdr\n// @shaderwall hdr',SDR+'\n// @shaderwall hdr','/* note */ // @shaderwall hdr'):
            with self.subTest(source=source),self.assertRaises(ValueError): c.image_hdr(source)
    def test_graph_image_only(self):
        obj=json.loads((ROOT/'fixtures/hdr-graph.json').read_text())
        b,hdr=p.parse(obj,{},ROOT,{})
        self.assertTrue(p.image_hdr(obj))
        obj['Shader']['renderpass'][-1]['code']=obj['Shader']['renderpass'][-1]['code'].split('\n',1)[1]
        a,sdr=p.parse(obj,{},ROOT,{})
        self.assertFalse(p.image_hdr(obj))
        self.assertEqual(a,b);self.assertEqual(sdr[0],hdr[0])
        self.assertNotIn('swColorLut',hdr[0][3]);self.assertNotIn('swColorLut',sdr[-1][3]);self.assertIn('swColorLut',hdr[-1][3]);self.assertIn('sw_color=c;',hdr[0][3]);self.assertIn(c.SDR_OUTPUT,sdr[-1][3]);self.assertIn(c.HDR_OUTPUT,hdr[-1][3])
        self.assertEqual(sdr[-1][:3],hdr[-1][:3])
    def test_package_tag(self):
        obj=json.loads((ROOT/'fixtures/hdr-graph.json').read_text())
        a,passes=p.parse(obj,{},ROOT,{})
        compiled=[(i,s,ch,fake_dxbc()) for i,s,ch,w in passes]
        sdr=p.encode(a,compiled);hdr=p.encode(a,compiled,p.image_hdr(obj))
        self.assertEqual(sdr[:4],b'SWP5');self.assertEqual(hdr[:4],b'SWP5');self.assertEqual(sdr[12:16],b'\0'*4);self.assertEqual(hdr[12:16],b'\1'+b'\0'*3);self.assertEqual(sdr[:12]+sdr[16:],hdr[:12]+hdr[16:])
    def test_cache_separates_output_modes(self):
        fixture=CompilerTests('test_cache_hit');fixture.setUp()
        try:
            a=fixture.compile(c.wrap(SDR,'glsl'))
            b=fixture.compile(c.wrap(SOURCE,'glsl'))
            self.assertNotEqual(a,b);self.assertEqual(len(fixture.calls),6)
            self.assertEqual(b,fixture.compile(c.wrap(SOURCE,'glsl')))
            self.assertEqual(len(fixture.calls),6)
        finally: fixture.doCleanups()
if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(HDRTests))
    raise SystemExit(not result.wasSuccessful())
