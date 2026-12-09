import tempfile
import sys
import os
import unittest
from pathlib import Path
from verify_coverage import (VALIDATOR_CASES, FULL_GROUPS, MARKER, annotate_validator, audit_sources,
    audit_outputs, audit_execution, audit_python, audit_validator_sources, case_list, source_inventory, required_binaries, EXTENDED, SUPPORT)
from verify_schedule import python_jobs, run_jobs


class CoverageTests(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory(); self.addCleanup(t.cleanup)
        self.root=Path(t.name)/'root'; self.root.mkdir()
        self.out=Path(t.name)/'out'; self.out.mkdir()
        self.val=self.root/'build'/'validation'; self.val.mkdir(parents=True)

    def sources(self):
        for p in source_inventory():
            path=self.root/p;path.parent.mkdir(parents=True,exist_ok=True);path.touch()
        (self.root/'tools').mkdir()
        for name in ('test_gt7.py','test_shader_output.py'):(self.root/'tools'/name).touch()

    def outputs(self):
        for name in required_binaries() | EXTENDED.keys(): (self.val/(name+'.exe')).touch()
        for name in SUPPORT: (self.val/name).touch()

    def evidence(self, groups):
        rows=[]; logs={}
        for case in case_list(groups, product_locales=(self.root/'locales').is_dir()):
            if case.marker:
                logs.setdefault(case.group, []).append(MARKER+case.marker)
            else:
                log=case.step+'.log'; (self.out/log).touch()
                rows.append({'name':case.step,'exit':0,'argv':[str(self.val/(case.binary+'.exe'))],'log':log})
        for group, lines in logs.items():
            log=group+'.log';(self.out/log).write_text('\n'.join(lines)+'\n')
            rows.append({'name':group,'exit':0,'argv':['cmd.exe','/d','/c','validate_'+group+'.cmd'],'log':log})
        return rows

    def test_inventory_matches_groups(self):
        self.sources();self.assertEqual(audit_sources(self.root),[])
        self.outputs();self.assertEqual(audit_outputs(self.val),[])

    def test_unregistered_and_missing_source_fail(self):
        self.sources();(self.root/'tests/new_test.cc').touch();(self.root/'tests/settings_test.cpp').unlink()
        errors=audit_sources(self.root);self.assertTrue(any('new_test.cc' in e for e in errors));self.assertTrue(any('settings_test.cpp' in e for e in errors))

    def test_missing_standalone_script_fails(self):
        self.sources();(self.root/'tools/test_gt7.py').unlink()
        self.assertIn('Registered Python script missing: tools/test_gt7.py',audit_sources(self.root))

    def test_unregistered_and_missing_binary_fail(self):
        self.outputs();(self.val/'orphan.exe').touch();(self.val/'settings_test.exe').unlink()
        errors=audit_outputs(self.val);self.assertEqual(len(errors),2)

    def test_experiment_requires_explicit_flag(self):
        self.outputs();(self.val/'abi_session_test.exe').touch()
        self.assertTrue(audit_outputs(self.val));self.assertEqual(audit_outputs(self.val,True),[])

    def test_all_required_cases_have_execution_evidence(self):
        (self.root/'locales').mkdir();rows=self.evidence(FULL_GROUPS)
        result=audit_execution(self.root,self.out,rows,FULL_GROUPS)
        self.assertEqual(result['errors'],[]);self.assertEqual(len(result['cases']),91)
        self.assertTrue(all(x['status']=='not-qualified-by-this-gate' for x in result['excluded']))

    def test_zero_exit_parent_without_marker_fails(self):
        rows=self.evidence(['graph']);(self.out/'graph.log').write_text('all done\n')
        self.assertTrue(audit_execution(self.root,self.out,rows,['graph'])['errors'])

    def test_duplicate_marker_fails(self):
        rows=self.evidence(['graph']);p=self.out/'graph.log';p.write_text(p.read_text()+p.read_text())
        self.assertTrue(audit_execution(self.root,self.out,rows,['graph'])['errors'])

    def test_wrong_binary_even_same_filename_fails(self):
        rows=self.evidence(['smoke']);rows[0]['argv']=[str(self.root/'settings_test.exe')]
        self.assertTrue(audit_execution(self.root,self.out,rows,['smoke'])['errors'])

    def test_missing_direct_log_fails(self):
        rows=self.evidence(['smoke']);(self.out/rows[0]['log']).unlink()
        self.assertTrue(audit_execution(self.root,self.out,rows,['smoke'])['errors'])

    def test_failed_child_fails(self):
        rows=self.evidence(['smoke']);rows[0]['exit']=1
        self.assertTrue(audit_execution(self.root,self.out,rows,['smoke'])['errors'])

    def test_locale_optional_invocation(self):
        rows=self.evidence(['locale']);self.assertEqual(audit_execution(self.root,self.out,rows,['locale'])['errors'],[])
        (self.root/'locales').mkdir();self.assertTrue(audit_execution(self.root,self.out,rows,['locale'])['errors'])

    def test_marker_inserted_inside_cpu_guard(self):
        lines=[]
        for name in VALIDATOR_CASES['settings']:
            lines.append('  build\\validation\\'+name+'.exe || exit /b 1\n')
        text='if /i not "%~3"=="--cpu-owned" (\n'+lines[0]+')\n'+''.join(lines[1:])
        out=annotate_validator(text,'settings');self.assertIn('  echo SW_VERIFY_EXECUTED settings:settings_test:1\n)',out)
        with self.assertRaises(ValueError):annotate_validator(text.replace('settings_test.exe','unmapped.exe'),'settings')

    def test_python_discovery_and_standalone(self):
        folder=self.root/'tools';folder.mkdir()
        for name in ('test_gt7.py','test_shader_output.py','test_new.py'):(folder/name).touch()
        jobs=python_jobs(self.root,'python');self.assertEqual({j.name for j in jobs},{'python-test_gt7','python-test_new'})
        rows=[]
        for j in jobs:
            log=j.name+'.log';rows.append({'name':j.name,'argv':list(j.argv),'exit':0,'log':log})
            (self.out/log).write_text('PASS: 60312 neutral/colour cases; fixture\n' if j.name.endswith('gt7') else 'Ran 2 tests in 0.001s\n\nOK (skipped=1)\n')
        r=audit_python(self.root,self.out,rows,'python');self.assertEqual(r['errors'],[])
        (self.out/'python-test_new.log').write_text('Ran 0 tests in 0.000s\n\nOK\n');self.assertTrue(audit_python(self.root,self.out,rows,'python')['errors'])
        (self.out/'python-test_gt7.log').write_text('Ran 0 tests in 0.000s\n\nOK\n');self.assertEqual(len(audit_python(self.root,self.out,rows,'python')['errors']),2)

    def test_detached_marker_cannot_claim_coverage(self):
        for group,names in VALIDATOR_CASES.items():
            text=''.join('build\\validation\\'+name+'.exe || exit /b 1\n' for name in names)
            (self.root/f'validate_{group}.cmd').write_text(annotate_validator(text,group))
        self.assertEqual(audit_validator_sources(self.root),[])
        path=self.root/'validate_settings.cmd';text=path.read_text()
        path.write_text(text.replace('build\\validation\\settings_test.exe || exit /b 1\n',''))
        self.assertTrue(audit_validator_sources(self.root))

    def test_real_unittest_success_with_zero_tests_rejected(self):
        folder=self.root/'tools';folder.mkdir()
        (folder/'test_real.py').write_text('import unittest\nclass Test(unittest.TestCase):\n    def test_true(self):self.assertTrue(True)\n')
        (folder/'test_empty.py').write_text('def main():pass\n')
        rows=run_jobs(python_jobs(self.root,sys.executable),self.root,os.environ.copy(),self.out)
        # Python 3.13+ returns 5 for empty discovery; older releases return 0.
        self.assertEqual(next(r['exit'] for r in rows if r['name']=='python-test_real'),0)
        self.assertIn(next(r['exit'] for r in rows if r['name']=='python-test_empty'),(0,5))
        report=audit_python(self.root,self.out,rows,sys.executable)
        self.assertEqual(len(report['errors']),1);self.assertIn('test_empty',report['errors'][0])

if __name__=='__main__':unittest.main()
