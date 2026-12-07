import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

P=Path(__file__).resolve().parents[1]/'tools/root11_integrate.py'
spec=importlib.util.spec_from_file_location('root11_integrate',P)
m=importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)

class Tests(unittest.TestCase):
    def test_root_sites(self):
        for graph,inc,var in [(False,'d3d12_native_layout.h','desc'),(True,'d3d12_graph_texture.h','d')]:
            s=f'#include "{inc}"\n    return make_root(gpu, {var});\n'
            out=m.root(s,graph)
            self.assertIn('try_wallpaper_root11',out)
            self.assertIn('return make_root',out)
            with self.assertRaises(ValueError):m.root(s+s,graph)
    def test_apply_and_fail_closed(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            (root/'src').mkdir()
            originals={'src/d3d12_device.h':'    uint64_t next = 1;\n',
                       'src/d3d12_single.h':'#include "d3d12_native_layout.h"\n    return make_root(gpu, desc);\n',
                       'src/d3d12_graph.h':'#include "d3d12_graph_texture.h"\n    return make_root(gpu, d);\n',
                       'build.zig':''.join(f'        testProgram(b, target, optimize, .{{\n            .name = "{a}",\n        }});\n' for a in ('d3d12_native_layout_test','d3d12_frame_leases_test','dxc_runtime_test'))}
            for p,s in originals.items():(root/p).write_text(s)
            patch=m.generate(root)
            for p,s in originals.items():self.assertEqual((root/p).read_text(),s)
            for opt in ['--check','']:
                subprocess.run(['git','apply']+([opt] if opt else [])+['-'],cwd=root,input=patch,text=True,check=True)
            self.assertIn('d3d12_root11_dxc_test',(root/'build.zig').read_text())
            # Run again with an ambiguous device anchor: no partial output.
            (root/'src/d3d12_device.h').write_text('    uint64_t next = 1;\n'*2)
            p=subprocess.run([sys.executable,str(P),str(root)],capture_output=True,text=True)
            self.assertNotEqual(p.returncode,0)
            self.assertEqual(p.stdout,'')
if __name__=='__main__':unittest.main()
