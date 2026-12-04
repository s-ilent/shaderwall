import copy
import json
import tempfile
import unittest
from pathlib import Path
import pack_wallpaper as p
from test_compiler import fake_dxbc
from make_graph_fixture import generate
class PackageTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup);self.d=Path(self.tmp.name);generate(self.d);self.obj=json.loads((self.d/'graph.json').read_text());self.mapping=json.loads((self.d/'assets.json').read_text());self.scales={'Buffer A':.5}
    def parse(self):return p.parse(self.obj,self.mapping,self.d,self.scales)
    def test_sorted(self):
        a,b=self.parse();self.assertEqual([x[0] for x in b],[0,1,2,3,4]);self.assertEqual(b[0][1],500);self.assertEqual(b[0][2][0],(1,0,0,0));self.assertEqual(b[1][2][1],(1,2,0,0))
    def test_bindings(self):
        a,b=self.parse();w=b[-1][3];self.assertIn('binding=3) uniform sampler2D iChannel0',w);self.assertIn('binding=4) uniform sampler2D iChannel1',w);self.assertIn('binding=5) uniform samplerCube iChannel2',w);self.assertIn('binding=6) uniform sampler2D iChannel3',w);self.assertIn('binding=2',w)
    def test_orientation_and_alpha(self):
        _,b=self.parse();self.assertIn('mainImage(c,gl_FragCoord.xy); sw_color=c;',b[0][3]);self.assertIn('iResolution.y - gl_FragCoord.y',b[-1][3]);self.assertIn('clamp(c.rgb',b[-1][3])
    def test_encode(self):
        a,b=self.parse();data=p.encode(a,[(i,s,c,fake_dxbc()) for i,s,c,w in b]);self.assertEqual(data[:12],b'SWP1\x03\0\0\0\x05\0\0\0');self.assertIn(b'\x89PNG',data);self.assertEqual(data.count(b'DXBC'),5)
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
if __name__=='__main__':unittest.main(verbosity=2)
