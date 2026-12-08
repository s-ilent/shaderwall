"""Portable HDR wrapper, package and cache tests (not real GPU execution)."""
import json
import subprocess
import sys
import tempfile
from unittest.mock import patch
import corpus_check as cc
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
    def test_surface_encoding_independent_of_hdr(self):
        for source in (SDR, '// @shaderwall encoding linear\n' + SDR, SOURCE):
            wrapped = c.wrap(source, 'glsl')
            self.assertIn('uint preview; uint _encoding; uint _lutDomain; uint _wallpaperExposureBits;', wrapped)
            self.assertIn('iDisplay._encoding', wrapped)
        # The baker shader source lives beside the win32 baker rather than inside it since the
        # LUT source was extracted for the D3D12 path, so the intent is checked across both.
        baker = (ROOT/'src/color_lut_win.h').read_text() + (ROOT/'src/color_lut_source.h').read_text()
        self.assertIn('iDisplay._lutDomain', baker)
        self.assertNotIn('iDisplay._encoding', baker)

    def test_pq_presentation(self):
        for source in (SDR, '// @shaderwall encoding linear\n' + SDR, SOURCE):
            wrapped = c.wrap(source, 'glsl')
            self.assertIn('swPresentPQ(', wrapped)
            self.assertEqual(wrapped.count('float swGT7PQ('), 1)
            self.assertEqual(wrapped.count('float3 swGT7To2020('), 1)
        obj = json.loads((ROOT/'fixtures/hdr-graph.json').read_text())
        _, passes = p.parse(obj, {}, ROOT, {})
        self.assertNotIn('swPresentPQ', passes[0][3])
        self.assertIn('swPresentPQ', passes[-1][3])

    def test_json_equivalence(self):
        obj=json.dumps({'Shader':{'renderpass':[{'type':'image','code':SOURCE}]}})
        self.assertEqual(c.wrap(obj,'json'),c.wrap(SOURCE,'glsl'))
    def test_declarations(self):
        self.assertTrue(c.image_hdr(SOURCE))
        self.assertFalse(c.image_hdr('/* // @shaderwall hdr */\n'+SDR))
        self.assertTrue(c.image_hdr('\ufeff// @shaderwall hdr\r\n'+SDR))
        for source in ('// @shaderwall hdr yes','// @shaderwall unknown','// @shaderwall hdr\n// @shaderwall hdr',SDR+'\n// @shaderwall hdr','/* note */ // @shaderwall hdr'):
            with self.subTest(source=source),self.assertRaises(ValueError): c.image_hdr(source)
    def test_gamut_and_encoding(self):
        linear = '// @shaderwall encoding linear\n' + SDR
        self.assertEqual(c.image_description(linear), (False, 'rec709', 'linear'))
        self.assertIn(c.LINEAR_SDR_OUTPUT, c.wrap(linear, 'glsl'))
        self.assertNotIn('swColorLut', c.wrap(linear, 'glsl'))
        for gamut in ('rec709', 'rec2020', 'display-p3'):
            source = '// @shaderwall gamut '+gamut+'\n'+SOURCE
            self.assertEqual(c.image_description(source), (True, gamut, 'linear'))
            self.assertIn('binding='+('10' if gamut == 'rec709' else '11')+') uniform sampler3D', c.wrap(source, 'glsl'))
            self.assertIn('swP3LutInput(c,10000.0/w)' if gamut == 'display-p3' else '#define SW_LUT_INPUT(c,w) c', c.wrap(source, 'glsl'))
            obj=json.loads((ROOT/'fixtures/hdr-graph.json').read_text())
            obj['Shader']['renderpass'][-1]['code']=source
            _, passes=p.parse(obj, {}, ROOT, {})
            self.assertIn('binding='+('10' if gamut == 'rec709' else '11')+') uniform sampler3D', passes[-1][3])
            self.assertNotIn('swColorLut', passes[0][3])
        for source in ('// @shaderwall gamut rec2020\n'+SDR, '// @shaderwall encoding srgb\n'+SOURCE,
                       '// @shaderwall gamut xyz\n'+SOURCE, '// @shaderwall gamut rec709 extra\n'+SOURCE,
                       '// @shaderwall gamut rec709\n// @shaderwall gamut rec2020\n'+SOURCE):
            with self.subTest(source=source), self.assertRaises(ValueError): c.image_description(source)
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
        self.assertEqual(sdr[:4],b'SWP7');self.assertEqual(hdr[:4],b'SWP7');self.assertEqual(sdr[12:16],b'\0'*4);self.assertEqual(hdr[12:16],b'\1'+b'\0'*3);self.assertEqual(sdr[:12]+sdr[16:],hdr[:12]+hdr[16:])
    def test_cache_separates_output_modes(self):
        fixture=CompilerTests('test_cache_hit');fixture.setUp()
        try:
            a=fixture.compile(c.wrap(SDR,'glsl'))
            b=fixture.compile(c.wrap(SOURCE,'glsl'))
            self.assertNotEqual(a,b);self.assertEqual(len(fixture.calls),6)
            self.assertEqual(b,fixture.compile(c.wrap(SOURCE,'glsl')))
            self.assertEqual(len(fixture.calls),6)
        finally: fixture.doCleanups()
    def test_removed_cli_override(self):
        for script in ('compile_shader.py', 'pack_wallpaper.py', 'corpus_check.py'):
            args = [str(ROOT/'shaders/hdr-abi.glsl'), '-o', 'unused'] if script != 'corpus_check.py' else [str(ROOT/'shaders'), '--out', 'unused']
            result = subprocess.run([sys.executable, str(ROOT/'tools'/script), *args, '--hdr'], capture_output=True, text=True)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertIn('unrecognized arguments: --hdr', result.stderr)

    def test_mixed_corpus_uses_source_snapshot(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)/'src'
            root.mkdir()
            (root/'sdr.glsl').write_text(SDR, encoding='utf-8')
            (root/'hdr.glsl').write_text(SOURCE, encoding='utf-8')
            graph = json.loads((ROOT/'fixtures/hdr-graph.json').read_text())
            graph_path = root/'hdr.json'
            graph_path.write_text(json.dumps(graph), encoding='utf-8')
            changed = json.loads(json.dumps(graph))
            changed['Shader']['renderpass'][-1]['code'] = changed['Shader']['renderpass'][-1]['code'].split('\n', 1)[1]
            def compile_graph(wrapped, *args, **kwargs):
                # Only graph wrappers declare the channel block at binding 2.
                if 'binding=2)' in wrapped.replace(' ', ''):
                    graph_path.write_text(json.dumps(changed), encoding='utf-8')
                return 'mock', fake_dxbc()
            out = Path(tmp)/'out'
            with patch.object(c, 'compiler_metadata', return_value={'tools': []}), patch.object(c, 'compile_bytes', side_effect=compile_graph):
                report = cc.run(root, out, ['mock'])
            self.assertEqual(report['schema'], 2)
            self.assertNotIn('hdr', report)
            rows = {r['path']: r for r in report['rows']}
            self.assertEqual({k: r['authored_hdr'] for k,r in rows.items()}, {'hdr.glsl': True, 'hdr.json': True, 'sdr.glsl': False})
            self.assertTrue(all(r['status'] == 'compiled' for r in rows.values()))
            self.assertFalse(p.image_hdr(json.loads(graph_path.read_text())))
            folder = out/Path(rows['hdr.json']['bytecode'][0]['file']).parent
            self.assertEqual((folder/'wallpaper.swp').read_bytes()[12:16], b'\x01\x00\x00\x00')

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(HDRTests))
    raise SystemExit(not result.wasSuccessful())
