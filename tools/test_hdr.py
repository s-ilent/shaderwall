"""Portable HDR wrapper, package and cache tests (not real GPU execution)."""
import json
from pathlib import Path
import unittest
import compile_shader as c
import pack_wallpaper as p
from test_compiler import fake_dxbc, CompilerTests
ROOT=Path(__file__).resolve().parents[1]
SOURCE=(ROOT/'shaders/hdr-abi.glsl').read_text()
class HDRTests(unittest.TestCase):
    def test_single_pass_hdr(self):
        s=c.wrap(SOURCE,'glsl',True)
        self.assertIn('sw_color = vec4(c.rgb, 1.0);',s)
        self.assertNotIn('clamp(c.rgb',s)
        self.assertIn('12.5',s)
        self.assertIn('-0.25',s)
    def test_sdr_unchanged(self):
        self.assertIn('clamp(c.rgb, 0.0, 1.0)',c.wrap(SOURCE,'glsl'))
        self.assertEqual(c.wrap(SOURCE,'glsl'),c.wrap(SOURCE,'glsl',False))
    def test_json_equivalence(self):
        obj=json.dumps({'Shader':{'renderpass':[{'type':'image','code':SOURCE}]}})
        self.assertEqual(c.wrap(obj,'json',True),c.wrap(SOURCE,'glsl',True))
    def test_graph_image_only(self):
        obj=json.loads((ROOT/'fixtures/hdr-graph.json').read_text())
        a,sdr=p.parse(obj,{},ROOT,{})
        b,hdr=p.parse(obj,{},ROOT,{},True)
        self.assertEqual(a,b);self.assertEqual(sdr[0],hdr[0])
        self.assertIn('sw_color=c;',hdr[0][3]);self.assertIn('clamp(c.rgb',sdr[-1][3]);self.assertIn('sw_color=vec4(c.rgb,1.0);',hdr[-1][3])
        self.assertEqual(sdr[-1][:3],hdr[-1][:3])
    def test_package_tag(self):
        obj=json.loads((ROOT/'fixtures/hdr-graph.json').read_text())
        a,passes=p.parse(obj,{},ROOT,{},True)
        compiled=[(i,s,ch,fake_dxbc()) for i,s,ch,w in passes]
        sdr=p.encode(a,compiled);hdr=p.encode(a,compiled,True)
        self.assertEqual(sdr[:4],b'SWP1');self.assertEqual(hdr[:4],b'SWPH');self.assertEqual(sdr[4:],hdr[4:])
    def test_cache_separates_output_modes(self):
        fixture=CompilerTests('test_cache_hit');fixture.setUp()
        try:
            a=fixture.compile(c.wrap(SOURCE,'glsl'))
            b=fixture.compile(c.wrap(SOURCE,'glsl',True))
            self.assertNotEqual(a,b);self.assertEqual(len(fixture.calls),6)
            self.assertEqual(b,fixture.compile(c.wrap(SOURCE,'glsl',True)))
            self.assertEqual(len(fixture.calls),6)
        finally: fixture.doCleanups()
if __name__=='__main__':
    # Avoid unittest discovery of the imported fixture test class.
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(HDRTests))
    raise SystemExit(not result.wasSuccessful())
