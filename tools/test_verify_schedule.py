import os
from pathlib import Path
import sys
import tempfile
import time
import unittest
from verify_schedule import Job, native_jobs, python_jobs, run_jobs, workers


class ScheduleTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.out = self.root / 'logs'
        self.out.mkdir()
        self.env = dict(os.environ, SHADERWALL_JOBS='2')

    def job(self, name, code, parallel=True):
        return Job(name, (sys.executable, '-c', code), parallel, 10)

    def test_real_concurrency_bound_and_serial_barrier(self):
        # Every worker writes its real monotonic interval, and the serial job
        # runs after both parallel waves; no unreliable elapsed-time threshold.
        code = 'import time; print(time.monotonic(), flush=True); time.sleep(.2); print(time.monotonic(), flush=True)'
        jobs = [self.job(str(i), code) for i in range(4)] + [self.job('serial', code, False)]
        rows = run_jobs(jobs, self.root, self.env, self.out)
        self.assertEqual([r['name'] for r in rows], [j.name for j in jobs])
        intervals = [tuple(map(float, (self.out / (j.name+'.log')).read_text().split())) for j in jobs]
        self.assertTrue(any(a < d and c < b for i,(a,b) in enumerate(intervals[:4]) for c,d in intervals[i+1:4]))
        self.assertLessEqual(max(sum(a <= t < b for a,b in intervals[:4]) for t,_ in intervals[:4]), 2)
        self.assertGreaterEqual(intervals[-1][0], max(b for a,b in intervals[:4]))
        self.assertTrue(all(r['exit']==0 for r in rows))

    def test_failure_and_private_scratch(self):
        code = 'import os,pathlib; p=pathlib.Path(os.environ["TEMP"])/"same"; p.write_text("private"); print(p);'
        jobs = [self.job('ok',code),self.job('bad', code+'raise SystemExit(7)'),self.job('later',code,False)]
        rows = run_jobs(jobs,self.root,self.env,self.out)
        self.assertEqual([r['exit'] for r in rows], [0,7,0])
        for name in ('ok','bad','later'):
            self.assertEqual((self.out/'cpu-scratch'/name/'same').read_text(),'private')

    def test_unknown_python_serial_and_nested_discovery_fallback(self):
        tools=self.root/'tools';tools.mkdir()
        for name in ('test_compiler.py','test_future_gpu.py','other.py'):(tools/name).touch()
        jobs=python_jobs(self.root,sys.executable)
        self.assertEqual([(j.name,j.parallel) for j in jobs],[('python-test_compiler',True),('python-test_future_gpu',False)])
        (tools/'nested').mkdir();(tools/'nested'/'__init__.py').touch()
        self.assertEqual(python_jobs(self.root,sys.executable)[0].name,'python-tests')

    def test_native_allowlist_and_worker_cap(self):
        jobs=native_jobs(self.root,['static','performance'])
        self.assertIn('cpu-animation_metadata_test',[j.name for j in jobs])
        self.assertNotIn('cpu-graph_abi_test',[j.name for j in jobs])
        self.assertLessEqual(workers({'SHADERWALL_JOBS':'99'},99),8)
        self.assertEqual(workers({'SHADERWALL_JOBS':'1'},99),1)

    def test_duplicate_jobs_rejected(self):
        job=self.job('same','pass')
        with self.assertRaises(ValueError):run_jobs([job,job],self.root,self.env,self.out)


if __name__ == '__main__':unittest.main()
