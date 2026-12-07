"""Synthetic reports only; never invoke a renderer from these tests."""
import argparse
import csv
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import compare_backends as b
import benchmark_identity_integrate as integration


def container(tag, payload=b'abcd'):
    return b'DXBC'+bytes(16)+struct.pack('<IIII',1,44+len(payload),1,36)+tag+struct.pack('<I',len(payload))+payload


def series(x,n):
    return dict(n=n,mean=x,p50=x,p95=x,p99=x,sd=0 if n>1 else None)


class Compare(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name)
        self.source=self.root/'aurora.hlsl';self.source.write_text('source',encoding='utf-8')
        self.args=argparse.Namespace(rounds=1,phase_seconds=10,warmup=5,monitor='primary',cooldown=0,
            profile='smoke',backends='ABC',shaders=self.root,bin=self.root,out=self.root)
        self.plan=b.make_plan(self.args);self.plan['file_sha256']={str(self.source):b.sha(self.source)}
        b.dump(self.root/'plan.json',self.plan)
        for r in self.plan['runs']: self.make_run(r)
    def tearDown(self): self.temp.cleanup()
    def make_run(self,r):
        d=self.root/r['id'];d.mkdir();(d/'run-shader.hlsl').write_bytes(self.source.read_bytes())
        b.dump(d/'status.json',{'returncode':0})
        phases=[]; rows=[];tele=[]
        for i,k in enumerate(b.KINDS):
            active=k in ('solid','shader');n=100 if active else 0
            p=dict(kind=k,fps=20,scale=.5,repeat=0,config=0,complete=True,resident_primed=k=='resident',
                   duration_s=5,paused_s=0,presents=n,present_rate=n/5,missed_deadlines=0,timing_rejected=0,
                   gpu_pass_ms=[series(None,0) for _ in range(5)])
            for m in b.METRICS:p[m]=series(1.,5)
            for m in ('gpu_draw_ms','cpu_submit_ms','present_ms','frame_interval_ms'):p[m]=series(.1,n) if n else series(None,0)
            p['board_watts']=series(80 if k=='idle' else 79 if r['backend']=='B' else 82,5)
            phases.append(p)
            for f in range(n):rows.extend([(i,f,'present'),(i,f,'gpu')])
            for _ in range(5):tele.append((i,p['board_watts']['mean']))
            if k=='idle':continue
            identity=d/f'run-identity-{i}';identity.mkdir()
            for name in ('adapter.txt','monitor.txt','extent.txt','display.bin','wrapped-vs.hlsl','wrapped-4.hlsl'):(identity/name).write_bytes(name.encode())
            for name in ('vertex.bin','pass-4.bin'):(identity/name).write_bytes(container(b'DXIL' if r['backend']=='C' else b'SHEX'))
        b.dump(d/'run-summary.json',dict(complete=True,phase_s=10,warmup_s=5,foreground_pause=True,
             output_color_space='sRGB-SDR',swapchain_format='B8G8R8A8_UNORM',output_width=3840,output_height=2160,pci='pci',version='test',phases=phases))
        for name,header,records in [('run-frames.csv',('phase','frame','event'),rows),('run-telemetry.csv',('phase','board_watts'),tele)]:
            with (d/name).open('w',newline='') as f: w=csv.writer(f);w.writerow(header);w.writerows(records)
    def analyze(self):return b.analyze(self.root)
    def mutate(self,rid,change):
        p=self.root/rid/'run-summary.json';s=json.loads(p.read_text());change(s);b.dump(p,s)
    def test_good_and_negative_delta(self):
        result=self.analyze();self.assertEqual(len(result['pairs']),2)
        self.assertTrue(all(not p['errors'] for p in result['pairs']))
        self.assertEqual(result['pairs'][0]['deltas']['shader']['incremental_watts'],-3)
        self.assertEqual(result['runs']['c00-r00-B']['values']['resident']['incremental_watts'],-1)
        self.assertTrue((self.root/'comparison.csv').exists())
    def test_wrong_dxbc(self):
        for i in (3,5):(self.root/'c00-r00-B'/f'run-identity-{i}'/'pass-4.bin').write_bytes(container(b'SHEX',b'zzzz'))
        result=self.analyze();self.assertIn('DXBC bytes differ',result['pairs'][0]['errors'][0]);self.assertFalse(result['pairs'][1]['errors'])
    def test_missing_identity(self):
        (self.root/'c00-r00-A'/'run-identity-3'/'vertex.bin').unlink()
        self.assertTrue(self.analyze()['pairs'][0]['errors'])
    def test_wrong_presentation(self):
        self.mutate('c00-r00-B',lambda s:s.update(swapchain_format='wrong'))
        self.assertTrue(all(p['errors'] for p in self.analyze()['pairs']))
    def test_paused(self):
        self.mutate('c00-r00-A',lambda s:s['phases'][3].update(paused_s=1))
        self.assertTrue(self.analyze()['pairs'][0]['errors'])
    def test_incomplete(self):
        self.mutate('c00-r00-A',lambda s:s.update(complete=False))
        self.assertTrue(self.analyze()['pairs'][0]['errors'])
    def test_missing_power(self):
        self.mutate('c00-r00-B',lambda s:[p.update(board_watts=series(None,0)) for p in s['phases']])
        (self.root/'c00-r00-B'/'run-telemetry.csv').write_text('phase,board_watts\n')
        result=self.analyze();self.assertFalse(result['pairs'][0]['errors'])
        self.assertNotIn('incremental_watts',result['pairs'][0]['deltas']['shader'])
    def test_drift(self):
        self.mutate('c00-r00-A',lambda s:s['phases'][4].update(board_watts=series(90,5)))
        p=self.root/'c00-r00-A'/'run-telemetry.csv'
        p.write_text(p.read_text().replace('4,80','4,90'))
        result=self.analyze();self.assertIsNone(result['runs']['c00-r00-A']['values']['shader']['incremental_watts'])
    def test_duplicate_csv(self):
        p=self.root/'c00-r00-A'/'run-frames.csv'
        with p.open('a') as f:f.write('1,0,present\n')
        self.assertTrue(self.analyze()['pairs'][0]['errors'])
    def test_wrapped_source_mismatch(self):
        for i in (3,5):(self.root/'c00-r00-C'/f'run-identity-{i}'/'wrapped-4.hlsl').write_text('different')
        self.assertTrue(self.analyze()['pairs'][1]['errors'])
    def test_schedule(self):
        self.args.rounds=6
        order=b.make_plan(self.args)['runs'];self.assertEqual([''.join(r['backend'] for r in order[i:i+3]) for i in range(0,18,3)],list(b.ORDERS))
        self.assertTrue(all('--no-config' in r['argv'] and '--d3d12-debug' not in r['argv'] for r in order))
    def test_container(self):
        self.assertEqual(b.container_kind(container(b'DXIL')),'DXIL')
        self.assertEqual(b.container_kind(container(b'SHEX')),'DXBC')
        self.assertEqual(b.container_kind(container(b'DXIL')[:-1]),'invalid')
    def test_fail_closed_integration(self):
        with self.assertRaises(ValueError):integration.renderer('')
        with self.assertRaises(ValueError):integration.once('xx','x','y')

if __name__=='__main__':unittest.main()
