import shutil
import subprocess
import tempfile
from pathlib import Path
import unittest
from verify_depgraph import read_depfile, index, affected


class DependencyGraphTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which('clang++'), 'clang++ unavailable')
    def test_actual_compiler_traces_multiple_configurations(self):
        with tempfile.TemporaryDirectory(prefix='sw deps ') as tmp:
            root = Path(tmp).resolve()
            (root/'shared.h').write_text('#pragma once\n')
            (root/'leaf header.h').write_text('#pragma once\n')
            (root/'other.h').write_text('#pragma once\n')
            (root/'main.cpp').write_text('#include "shared.h"\n#ifdef SPECIAL\n#include "leaf header.h"\n#endif\nint main(){return 0;}\n')
            (root/'other.cpp').write_text('#include "shared.h"\n#include "other.h"\nint other(){return 1;}\n')
            roster=[]; traces=[]
            for name, source, flags in [('ordinary','main.cpp',[]),('special','main.cpp',['-DSPECIAL']),('other','other.cpp',[])]:
                dep=root/(name+'.d'); obj=root/(name+'.o')
                subprocess.run(['clang++','-std=c++23',*flags,'-MD','-MF',str(dep),'-MT','swverify','-c',source,'-o',str(obj)],cwd=root,check=True)
                row={'target':name,'configuration':name,'source':source}
                roster.append(row);traces.append(dict(row,cwd=str(root),depfile=str(dep)))
            reverse=index(root,roster,traces)
            self.assertEqual(affected(reverse,['leaf header.h'])['targets'],['special'])
            self.assertEqual(affected(reverse,['shared.h'])['targets'],['ordinary','other','special'])
            self.assertEqual(affected(reverse,['other.h'])['targets'],['other'])
            self.assertTrue(affected(reverse,['new.h'])['requires_full'])
            with self.assertRaises(ValueError):index(root,roster,traces[:-1])
            with self.assertRaises(ValueError):index(root,roster,traces+[traces[0]])
            (root/'other.h').unlink()
            with self.assertRaises(ValueError):index(root,roster,traces)

    def test_reject_unsupported_make_syntax(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/'out.d'
            for bad in ['wrong: a.h','swverify: $(VAR)','swverify: a.h\nb.h:', 'swverify:']:
                p.write_text(bad)
                with self.assertRaises(ValueError):read_depfile(p)


if __name__=='__main__':unittest.main()
