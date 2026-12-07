import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import zipfile
import release_pack as r
import corpus_check as cc
import compile_shader as c
import pack_wallpaper as p

ROOT=Path(__file__).resolve().parents[1]

# Minimal catalogue for synthetic stages: two entries, one per output mode.
CATALOG_TOML = '''version = 1

[default]
sdr = "aurora"
hdr = "hdr-aurora"

[[bundled]]
id = "aurora"
file = "aurora.hlsl"
title = "Aurora"

[[bundled]]
id = "hdr-aurora"
file = "hdr-aurora.hlsl"
title = "Aurora HDR"
'''

def fake_pe(subsystem=3,machine=0x8664,dll=b'kernel32.dll'):
    # Synthetic structural fixture. Not executable, not a real Windows build.
    b=bytearray(1024);b[:2]=b'MZ';struct.pack_into('<I',b,60,128);b[128:132]=b'PE\0\0'
    struct.pack_into('<HH',b,132,machine,1);struct.pack_into('<HH',b,148,240,2);o=152
    struct.pack_into('<H',b,o,0x20b);struct.pack_into('<H',b,o+68,subsystem);struct.pack_into('<I',b,o+108,16);struct.pack_into('<II',b,o+120,4096,40)
    s=o+240;struct.pack_into('<IIII',b,s+8,512,4096,512,512)
    struct.pack_into('<IIIII',b,512,0,0,0,4096+64,0);b[576:576+len(dll)]=dll
    return bytes(b)

class ReleaseTests(unittest.TestCase):
    def setUp(self):self.t=tempfile.TemporaryDirectory();self.addCleanup(self.t.cleanup);self.d=Path(self.t.name)
    def make_stage(self,variant='runtime',root=None):
        suffix='-import' if variant=='import' else ''
        s=(root or self.d)/f"ShaderWall-{r.version(ROOT)}-win-x64{suffix}"
        (s/'shaders').mkdir(parents=True)
        for name,sub in r.EXES.items():(s/name).write_bytes(fake_pe(sub))
        (s/r.COMPILER_DLL).write_bytes(fake_pe(2,dll=b'd3dcompiler_47.dll'))
        for name in r.NOTICES:(s/name).write_text("Synthetic notice for packaging test only")
        for name in r.DOCS:
            p=s/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text("Synthetic document")
        (s/'shaders'/'aurora.hlsl').write_text('void mainImage(out float4 c,float2 p){c=1;}')
        (s/'shaders'/'hdr-aurora.hlsl').write_text('void mainImage(out float4 c,float2 p){c=1;}')
        # The shipped catalogue names the bundled files packaging must require.
        (s/r.CATALOG).write_text(CATALOG_TOML)
        (s/r.HISTORY).write_text("version = 1\n[payload]\naurora = [\"0123456789abcdef\"]\n")
        if variant=='import':
            for name in r.TOOLS:
                p=s/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text("# synthetic tool")
            (s/'shaders'/'gradient.glsl').write_text('void mainImage(out vec4 c,vec2 p){c=vec4(1);}')
            (s/'shaders'/'aurora.json').write_text('{}')
        return s
    def test_pe(self):self.assertEqual(r.pe_info(fake_pe(),3)['normal_imports'],['kernel32.dll'])
    def test_machine(self):
        with self.assertRaises(ValueError):r.pe_info(fake_pe(machine=0x14c),3)
    def test_subsystem(self):
        with self.assertRaises(ValueError):r.pe_info(fake_pe(),2)
    def test_import(self):
        for dll in (b'python311.dll',b'nvml.dll',b'vcruntime140.dll'):
            with self.assertRaises(ValueError):r.pe_info(fake_pe(dll=dll),3)
    def test_truncated(self):
        for n in (0,60,132,200,500,700):
            with self.assertRaises(ValueError):r.pe_info(fake_pe()[:n],3)
    def test_paths(self):
        for n in ('../a','/a','C:/a','a\\b','a//b','a/./b','a.','a '):self.assertFalse(r.safe_name(n),n)
        self.assertTrue(r.safe_name('shaders/aurora.hlsl'))
    def test_catalog_rejected_by_runtime_parser(self):
        # Rules the runtime enforces but the structural checks do not: an id with
        # capitals and a duplicate title both pass a field-presence check.
        # Which layer rejects first is an implementation detail; that packaging
        # refuses a catalogue the runtime refuses is the contract.
        cases={'an id with capitals':CATALOG_TOML.replace('id = "hdr-aurora"','id = "hdr-aurora-"').replace('title = "Aurora HDR"','title = "Aurora HDR"'),
               'a duplicate title':CATALOG_TOML.replace('title = "Aurora HDR"','title = "Aurora"'),
               'an unknown field':CATALOG_TOML.replace('title = "Aurora"','title = "Aurora"\nextra = 1'),
               'an oversize id':CATALOG_TOML.replace('id = "aurora"','id = "'+'a'*33+'"')}
        for n,(label,text) in enumerate(cases.items()):
            with self.subTest(label):
                # Each subtest needs its own stage directory name, so nest it in a
                # numbered root rather than reusing the shared one.
                case=self.d/f'case{n}'
                case.mkdir()
                stage=self.make_stage('runtime',case)
                (stage/r.CATALOG).write_text(text)
                with self.assertRaises(ValueError) as ctx:r.create(stage,case/'out.zip')
                self.assertIn('Invalid shader catalogue',str(ctx.exception))
    def test_catalog_oracle_unavailable(self):
        # No built parser means the catalogue is unproven, never silently valid.
        stage=self.make_stage()
        with patch.dict('os.environ',{'SHADERWALL_CATALOG_ORACLE':str(self.d/'absent.exe')}):
            with self.assertRaises(ValueError) as ctx:r.create(stage,self.d/'x.zip')
        self.assertIn('could not be validated',str(ctx.exception))
    def test_pack(self):
        stage=self.make_stage()
        a=self.d/'a.zip';b=self.d/'b.zip';r.create(stage,a);r.create(stage,b)
        self.assertEqual(a.read_bytes(),b.read_bytes());m=r.verify(a);self.assertEqual(m['status'],'candidate-unverified')
        self.assertEqual(m['root'],stage.name);self.assertNotIn('tools/compile_shader.py',m['files'])
        with self.assertRaises(ValueError):r.create(stage,a)
        tools=self.make_stage('import');r.create(tools,self.d/'tools.zip');self.assertIn('tools/compile_shader.py',r.verify(self.d/'tools.zip')['files'])
    def test_tamper(self):
        stage=self.make_stage()
        a=self.d/'a.zip';r.create(stage,a)
        with zipfile.ZipFile(a,'a') as z:z.writestr('unexpected.txt','bad')
        with self.assertRaises(ValueError):r.verify(a)
    def test_legacy_flat_archive(self):
        files={}
        for name,sub in r.EXES.items():files[name]=fake_pe(sub)
        for name in r.NOTICES:files[name]=b"Synthetic notice for packaging test only"
        for name in r.LEGACY_DOCS:
            if name=='README.md' or name.startswith('docs/'):files[name]=b"Synthetic document"
        files['shaders/aurora.hlsl']=b'void mainImage(out float4 c,float2 p){c=1;}'
        files['shaders/hdr-aurora.hlsl']=b'void mainImage(out float4 c,float2 p){c=1;}'
        meta={'schema':1,'version':r.version(ROOT),'status':'candidate-unverified','variant':'runtime',
              'pe':{n:r.pe_info(b,r.EXES[n]) for n,b in files.items() if n in r.EXES},
              'files':{n:{'bytes':len(b),'sha256':r.digest(b)} for n,b in files.items()}}
        path=self.d/'legacy.zip'
        with zipfile.ZipFile(path,'w') as z:
            for n,b in files.items():z.writestr(n,b)
            z.writestr('manifest.json',json.dumps(meta))
        self.assertEqual(r.verify(path)['schema'],1)
    def test_corpus(self):
        report=cc.run(ROOT/'compatibility',self.d/'out');rows={x['path']:x for x in report['rows']}
        self.assertEqual(rows['unsupported-audio.json']['status'],'unsupported');self.assertEqual(rows['graph.json']['kind'],'graph');self.assertEqual(rows['graph.json']['passes'],5)
        self.assertEqual(sum(x['status']=='wrapper-ready' for x in rows.values()),6)
        self.assertFalse(report['compile_requested'])
    def test_corpus_fingerprints_once(self):
        from test_compiler import fake_dxbc
        tools = [self.d / f'tool{i}' for i in range(3)]
        for tool in tools:
            tool.write_bytes(b'fake tool')
        seen = []
        def compile_bytes(wrapped, cache, chosen, *, metadata):
            self.assertIsNone(cache)
            self.assertEqual(chosen, tools)
            seen.append(metadata)
            return 'test', fake_dxbc()
        with patch.object(c, 'compile_bytes', side_effect=compile_bytes), patch.object(c, 'fingerprint', wraps=c.fingerprint) as fingerprint:
            report = cc.run(ROOT/'compatibility', self.d/'out', tools)
            self.assertEqual(fingerprint.call_count, 3)
        self.assertEqual(len(seen), 10)
        self.assertTrue(all(m is seen[0] for m in seen))
        self.assertEqual(report['tools'], seen[0]['tools'])
        self.assertEqual(sum(r['status'] == 'compiled' for r in report['rows']), 6)

    def test_nested_json_does_not_abort_corpus(self):
        d = self.d/'src'; d.mkdir()
        (d/'deep.json').write_text('[' * 10000 + ']' * 10000)
        (d/'good.glsl').write_text('void mainImage(out vec4 c, in vec2 p) { c=vec4(1); }')
        report = cc.run(d, self.d/'out')
        self.assertEqual([r['status'] for r in report['rows']], ['input-error', 'wrapper-ready'])
        self.assertIn('JSON nesting', report['rows'][0]['reason'])

    def test_bad_corpus(self):
        d=self.d/'src';d.mkdir();(d/'bad.json').write_text('{');(d/'shape.json').write_text('{"renderpass":[null]}')
        report=cc.run(d,self.d/'out');self.assertTrue(all(x['status']=='input-error' for x in report['rows']))
        with self.assertRaises(ValueError):cc.run(d,d/'out')
    def test_bad_json_type(self):
        with self.assertRaises(ValueError):c.wrap('{"renderpass":[{"type":[] }]}','json')
    def test_spliced_comments(self):
        source='// continued comment \\\n#version ignored\nvoid mainImage(out vec4 c,vec2 p){c=vec4(1);}'
        self.assertIn(source,c.wrap(source,'glsl'))
        with self.assertRaises(ValueError):c.wrap('#inc\\\nlude "foo"\n','glsl')
    def test_bad_graph_inputs(self):
        for invalid in (None,{},[None]):
            obj={'renderpass':[{'type':'image','code':'x','inputs':invalid}]}
            with self.assertRaises(ValueError):p.parse(obj,{},ROOT,{})
if __name__=='__main__':unittest.main(verbosity=2)
