import json,tempfile,unittest
from pathlib import Path
import strata_audit as a

class Test(unittest.TestCase):
    def setUp(self):
        self.t=tempfile.TemporaryDirectory();self.addCleanup(self.t.cleanup);self.root=Path(self.t.name);self.lib=self.root/'library';self.base=self.lib/'shader-library';self.base.mkdir(parents=True)
    def make(self,name,code,bindings='[]',source='image.glsl'):
        d=self.base/name;d.mkdir();(d/'image.glsl').write_text(code);(d/'manifest.toml').write_text(f'[wallpaper]\nname="{name}"\nauthor="fixture"\npasses=["image"]\n[render_targets.image]\nsource="{source}"\nbindings={bindings}\n');return d
    def test_static(self):
        d=self.make('static','// iTime\nvoid mainImage(out vec4 c,in vec2 p){c=vec4(p/iResolution.xy,0,1);}')
        r,_=a.inspect(d);self.assertEqual(r['status'],'eligible');self.assertTrue(r['static_candidate'])
    def test_dynamic(self):
        d=self.make('dynamic','void mainImage(out vec4 c,in vec2 p){c=vec4(iTime);}')
        r,_=a.inspect(d);self.assertFalse(r['static_candidate']);self.assertEqual(r['sources'][0]['dynamic_tokens'],['iTime'])
    def test_audio(self):
        r,_=a.inspect(self.make('audio','texture(iChannel0,uv);','[{channel=0,type="audio"}]'));self.assertEqual(r['status'],'requires-bindings');self.assertEqual(r['reason'],'audio')
    def test_undeclared(self):
        r,_=a.inspect(self.make('chan','texture(iChannel0,uv);'));self.assertEqual(r['status'],'requires-bindings')
    def test_escape(self):
        d=self.make('escape','x',source='../escape.glsl');(self.base/'escape.glsl').write_text('x');self.assertRaises(ValueError,a.inspect,d)
    def test_preprocessor(self):
        self.assertFalse(a.analyze('#define TIME iTime\nfloat x=TIME;')['static_candidate'])
    def test_loop(self):
        self.assertEqual(a.analyze('/* for */ for(int i=0;i<3;i++){}')['loop_tokens'],1)
    def test_cli(self):
        self.make('static','void mainImage(out vec4 c,in vec2 p){c=vec4(1);}')
        self.make('audio','texture(iChannel0,uv);','[{channel=0,type="audio"}]');out=self.root/'out'
        self.assertEqual(a.main([str(self.lib),'--out',str(out),'--all']),0);r=json.loads((out/'audit.json').read_text());self.assertEqual([x['status'] for x in r['results']],['requires-bindings','eligible']);self.assertTrue((out/'static'/'source.json').is_file());self.assertFalse((out/'audio').exists())
    def test_compile_mock(self):
        self.make('static','void mainImage(out vec4 c,in vec2 p){c=vec4(1);}')
        fake=self.root/'fake.py';fake.write_text('import sys,struct\nfrom pathlib import Path\nPath(sys.argv[3]).write_bytes(b"DXBC"+bytes(16)+struct.pack("<IIII",1,48,1,36)+b"SHDR"+struct.pack("<I",4)+b"abcd")\n');out=self.root/'out'
        self.assertEqual(a.main([str(self.lib),'--out',str(out),'--all','--compile','--compiler',str(fake)]),0);r=json.loads((out/'audit.json').read_text())['results'][0];self.assertEqual(r['status'],'compiled');self.assertIn('--benchmark',r['benchmark_args'])
    def test_missing(self):
        out=self.root/'out';self.assertEqual(a.main([str(self.lib),'--out',str(out),'--slug','missing']),1)
if __name__=='__main__':unittest.main()
