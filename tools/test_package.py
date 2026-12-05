import copy
import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
import pack_wallpaper as p
from test_compiler import fake_dxbc
from make_graph_fixture import generate
class PackageTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup);self.d=Path(self.tmp.name);generate(self.d);self.obj=json.loads((self.d/'graph.json').read_text());self.mapping=json.loads((self.d/'assets.json').read_text());self.scales={'Buffer A':.5}
    def parse(self):return p.parse(self.obj,self.mapping,self.d,self.scales)
    def test_sorted(self):
        a,b=self.parse();self.assertEqual([x[0] for x in b],[0,1,2,3,4]);self.assertEqual(b[0][1],p.Resource(500));self.assertEqual(b[0][2][0],(1,0,0,0));self.assertEqual(b[1][2][1],(1,2,0,0))
    def test_bindings(self):
        a,b=self.parse();w=b[-1][3];self.assertIn('binding=3) uniform sampler2D iChannel0',w);self.assertIn('binding=4) uniform sampler2D iChannel1',w);self.assertIn('binding=5) uniform samplerCube iChannel2',w);self.assertIn('binding=6) uniform sampler2D iChannel3',w);self.assertIn('binding=2',w)
    def test_orientation_and_alpha(self):
        _,b=self.parse();self.assertIn('mainImage(c,gl_FragCoord.xy); sw_color=c;',b[0][3]);self.assertIn('iResolution.y - gl_FragCoord.y',b[-1][3]);self.assertIn('clamp(c.rgb',b[-1][3])
    def test_encode(self):
        a,b=self.parse();data=p.encode(a,[(i,s,c,fake_dxbc()) for i,s,c,w in b]);self.assertEqual(data[:16],b'SWP6\x03\0\0\0\x05\0\0\0\0\0\0\0');self.assertIn(b'\x89PNG',data);self.assertEqual(data.count(b'DXBC'),5)
    def test_declared_resources(self):
        _, passes = self.parse()
        self.assertEqual(passes[2][1], p.Resource(1000, p.FORMATS['r16f'], 1, 1))
        self.assertEqual(passes[3][1], p.Resource(1000, p.FORMATS['rg16f']))
        self.assertEqual(passes[4][1], p.Resource())
        for name, fmt in p.FORMATS.items():
            self.assertEqual(p.resource(f'// @shaderwall format {name}\n', 0, {}), p.Resource(1000, fmt))
        self.assertEqual(p.resource('// @shaderwall scale .25\n', 0, {}), p.Resource(250))
        self.assertEqual(p.resource('/* // @shaderwall format r8 */\nvoid x(){}', 0, {}), p.Resource())
    def test_invalid_declarations(self):
        invalid = ('format float', 'format', 'scale nan', 'scale 0', 'scale 1.1',
                   'size 0 2', 'size 2 16385', 'size 2', 'size 1.2 2', 'hdr', 'filter linear',
                   'format r8\n// @shaderwall format r16f', 'size 2 2\n// @shaderwall scale .5')
        for decl in invalid:
            with self.subTest(decl=decl), self.assertRaises(ValueError):
                p.resource('// @shaderwall ' + decl, 0, {})
        with self.assertRaises(ValueError): p.resource('// @shaderwall format r8', 4, {})
        with self.assertRaises(ValueError): p.resource('// @shaderwall size 2 2', 0, {'Buffer A': .5})
        with self.assertRaises(ValueError): p.resource('// @shaderwall scale .5', 0, {'Buffer A': .5})
        with self.assertRaises(ValueError): p.resource('void x(){}\n// @shaderwall format r8', 0, {})
        with self.assertRaises(ValueError): p.resource('/* x */ // @shaderwall format r8', 0, {})
        with self.assertRaises(ValueError): p.c.wrap('// @shaderwall format r8\nvoid x(){}', 'glsl')
    def test_missing_asset(self):
        self.mapping.clear();self.assertRaises(ValueError,self.parse)
    def test_missing_buffer(self):
        self.obj['Shader']['renderpass'].pop();self.assertRaises(ValueError,self.parse)
    def test_duplicate_channel(self):
        i=self.obj['Shader']['renderpass'][0]['inputs'];i.append(copy.deepcopy(i[0]));self.assertRaises(ValueError,self.parse)
    def test_unsupported_inputs(self):
        self.obj['Shader']['renderpass'][0]['inputs'][0]['ctype']='music';self.assertRaises(ValueError,self.parse)
    def test_unsupported_filter(self):
        self.obj['Shader']['renderpass'][0]['inputs'][0]['sampler']['filter']='magic';self.assertRaises(ValueError,self.parse)
    def test_srgb(self):
        self.obj['Shader']['renderpass'][0]['inputs'][1]['sampler']['srgb']='true';a,b=self.parse();self.assertTrue(any(flags==3 for kind,flags,faces in a))
    def test_source_channel_expectations(self):
        image = self.obj['Shader']['renderpass'][0]
        original = image['code']
        # Default sampling preserves the export flag; the explicit contract wins.
        for expected, json_srgb, flag in [('linear', False, 3), ('srgb', True, 1), ('data', True, 1), (None, True, 3), (None, False, 1)]:
            with self.subTest(expected=expected, json_srgb=json_srgb):
                image['code'] = (f'// @shaderwall channel1 {expected}\n' if expected else '') + original
                image['inputs'][1]['sampler']['srgb'] = json_srgb
                assets, passes = self.parse()
                self.assertEqual(assets[passes[-1][2][1][1]][1], flag)
        # The fixture decodes an image in a Buffer pass through its source header.
        assets, passes = self.parse()
        self.assertEqual(assets[passes[3][2][1][1]][1], 2)

    def test_same_image_different_sampling(self):
        image = self.obj['Shader']['renderpass'][0]
        image['inputs'][1]['src'] = '/fixture/srgb.png'
        image['inputs'][1]['sampler']['vflip'] = False
        image['code'] = '// @shaderwall channel1 data\n' + image['code']
        assets, passes = self.parse()
        decoded = passes[3][2][1][1]
        raw = passes[4][2][1][1]
        self.assertNotEqual(decoded, raw)
        self.assertEqual(assets[decoded][2], assets[raw][2])
        self.assertEqual((assets[decoded][1], assets[raw][1]), (2, 0))

    def test_cube_and_buffer_expectations(self):
        image = self.obj['Shader']['renderpass'][0]
        image['code'] = '// @shaderwall channel0 data\n// @shaderwall channel2 linear\n' + image['code']
        assets, passes = self.parse()
        self.assertEqual(passes[-1][2][0][0], 1)
        self.assertEqual(assets[passes[-1][2][2][1]][:2], (3, 2))

    def test_invalid_channel_expectations(self):
        image = self.obj['Shader']['renderpass'][0]
        original = image['code']
        for declaration in ('channel0 linear', 'channel0 srgb', 'channel4 data',
                            'channel1', 'channel1 xyz', 'channel1 linear extra',
                            'channel1 data\n// @shaderwall channel1 linear'):
            with self.subTest(declaration=declaration), self.assertRaises(ValueError):
                image['code'] = '// @shaderwall ' + declaration + '\n' + original
                self.parse()
        buffer = self.obj['Shader']['renderpass'][2]  # Buffer C has no inputs.
        image['code'] = original
        buffer['code'] = '// @shaderwall channel0 data\n' + buffer['code']
        with self.assertRaisesRegex(ValueError, 'no input binding'):
            self.parse()
        source = '// @shaderwall channel0 linear\nvoid mainImage(out vec4 c, vec2 p){c=vec4(0);}'
        with self.assertRaises(ValueError): p.c.wrap(source, 'glsl')
        with self.assertRaisesRegex(ValueError, 'no input binding'):
            p.parse({'renderpass': [{'type': 'image', 'code': source}]}, {}, self.d, {})

    def test_buffer_srgb_rejected(self):
        self.obj['Shader']['renderpass'][0]['inputs'][0]['sampler']['srgb']='true';self.assertRaises(ValueError,self.parse)
    def test_scale(self):
        self.scales['Image']=.5;self.assertRaises(ValueError,self.parse)
    def test_duplicate_pass(self):
        self.obj['Shader']['renderpass'].append(self.obj['Shader']['renderpass'][0]);self.assertRaises(ValueError,self.parse)
    def test_bad_dxbc(self):
        a,b=self.parse();self.assertRaises(ValueError,p.encode,a,[(i,s,c,b'no') for i,s,c,w in b])
    def test_common(self):
        self.obj['Shader']['renderpass'].append(dict(type='common',code='float helper(){return 1.;}'));_,b=self.parse();self.assertTrue(all('float helper' in w for i,s,c,w in b))
    def test_asset_read_limits(self):
        with patch.object(p, 'MAX_FACE', 1), self.assertRaises(ValueError):
            self.parse()
        with patch.object(p, 'MAX_PACKAGE', 16 + 88 * 5 + 12), self.assertRaises(ValueError):
            self.parse()

    def test_encode_exact_package_limit(self):
        assets, passes = self.parse()
        compiled = [(i, s, ch, fake_dxbc()) for i, s, ch, _ in passes]
        expected = p.encode(assets, compiled)
        with patch.object(p, 'MAX_PACKAGE', len(expected)):
            self.assertEqual(p.encode(assets, compiled), expected)
        with patch.object(p, 'MAX_PACKAGE', len(expected) - 1), self.assertRaises(ValueError):
            p.encode(assets, compiled)
        with patch.object(p, 'MAX_FACE', 1), self.assertRaises(ValueError):
            p.encode(assets, compiled)

    def test_packer_reuses_metadata_and_compiled_bytes(self):
        assets, passes = p.parse(self.obj, self.mapping, self.d, {})
        expected = p.encode(assets, [(i, s, ch, fake_dxbc()) for i, s, ch, _ in passes])
        tools = [self.d / f'tool{i}' for i in range(3)]
        for tool in tools:
            tool.write_bytes(b'fake tool')
        output = self.d / 'out.swp'
        metadata_seen = []

        def compile_bytes(wrapped, cache, chosen, *, metadata):
            self.assertEqual(chosen, tools)
            self.assertIsNone(cache)
            metadata_seen.append(metadata)
            return 'test', fake_dxbc()

        args = ['pack_wallpaper.py', str(self.d/'graph.json'), '--assets', str(self.d/'assets.json'),
                '-o', str(output), '--no-cache']
        with patch('sys.argv', args), patch.object(p.c, 'resolve', side_effect=tools), \
                patch.object(p.c, 'compile_bytes', side_effect=compile_bytes), \
                patch.object(p.c, 'fingerprint', wraps=p.c.fingerprint) as fingerprint, \
                contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(p.main(), 0)
            self.assertEqual(fingerprint.call_count, 3)
        self.assertEqual(len(metadata_seen), len(passes))
        self.assertTrue(all(m is metadata_seen[0] for m in metadata_seen))
        self.assertEqual(output.read_bytes(), expected)

    def test_standalone_glsl_hdr_package(self):
        source = self.d / 'standalone.glsl'
        source.write_text('// @shaderwall hdr\nvoid mainImage(out vec4 c,vec2 p){c=vec4(2.0);}', encoding='utf-8')
        output = self.d / 'standalone.swp'
        tools = [self.d / f'tool{i}' for i in range(3)]
        for tool in tools: tool.write_bytes(b'fake tool')
        wrapped = []
        def compile_bytes(code, cache, chosen, *, metadata):
            wrapped.append(code)
            return 'test', fake_dxbc()
        with patch('sys.argv',['pack_wallpaper.py',str(source),'-o',str(output),'--no-cache']), \
                patch.object(p.c,'resolve',side_effect=tools), patch.object(p.c,'compile_bytes',side_effect=compile_bytes), \
                contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(p.main(),0)
        self.assertEqual(output.read_bytes()[:16], b'SWP6\x00\x00\x00\x00\x01\x00\x00\x00\x01\x00\x00\x00')
        self.assertEqual(len(wrapped),1)
        self.assertIn(p.c.HDR_OUTPUT,wrapped[0])

if __name__=='__main__':unittest.main(verbosity=2)
