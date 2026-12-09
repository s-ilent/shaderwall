import json
from pathlib import Path
import tempfile
import unittest
from verify_timing import load,compare

class TimingTests(unittest.TestCase):
    def setUp(self):
        t=tempfile.TemporaryDirectory();self.addCleanup(t.cleanup);self.p=Path(t.name)
        self.g={'schema':2,'scope':'functional','status':'offscreen-pass-only','seconds':10,'cache':{'cold':False,'reused':True},'steps':[
            {'name':'build','exit':0,'seconds':3},{'name':'cpu-a','lane':'cpu-parallel','exit':0,'seconds':3},
            {'name':'cpu-b','lane':'cpu-parallel','exit':0,'seconds':3},{'name':'cpu-batch-cpu-a','exit':0,'seconds':4},
            {'name':'shader-d3d12','exit':0,'seconds':2}]}
        self.c={'schema':1,'status':'execution-accounted-for','errors':[],'cases':[{'case':'a','status':'executed-exit-zero'}]}
    def report(self):
        (self.p/'gate.json').write_text(json.dumps(self.g));(self.p/'coverage.json').write_text(json.dumps(self.c));return load(self.p)
    def test_overlap_not_double_counted(self):
        r=self.report();self.assertEqual(r['phase_seconds'],9);self.assertEqual(r['unattributed_seconds'],1)
    def test_different_coverage_not_equivalent(self):
        before=self.report();self.c['cases'].append({'case':'b','status':'executed-exit-zero'});after=self.report();self.assertIn('cases',compare(before,after)['different_fields'])
    def test_same_scope_comparison(self):
        before=self.report();self.g['seconds']=9.5;after=self.report();self.assertTrue(compare(before,after)['same_reported_scope_cache_and_coverage']);self.assertEqual(compare(before,after)['wall_delta_seconds'],-0.5)
    def test_incomplete_report_rejected(self):
        self.c['errors']=['missing'];self.assertRaises(ValueError,self.report)
    def test_unbounded_wave_rejected(self):
        self.g['steps'].pop(3);self.assertRaises(ValueError,self.report)

if __name__=='__main__':unittest.main()
