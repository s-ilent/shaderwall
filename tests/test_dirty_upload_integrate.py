import importlib.util
import pathlib
import subprocess
import sys
import tempfile
import unittest
P = pathlib.Path(__file__).resolve().parents[1] / 'tools' / 'dirty_upload_integrate.py'
spec = importlib.util.spec_from_file_location('dirty_upload_integrate', P)
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def fixture(graph=False, replay=False):
    kind = 'Graph' if graph else 'Native'
    inc = 'd3d12_graph_texture.h' if graph else 'd3d12_native_layout.h'
    call = f'{kind}Layout::write(mapped, slot, data);'
    return f'''#include "{inc}"
    unsigned char* mapped = nullptr;
        std::memset(mapped, 0, {kind}Layout::bytes);
        if (mapped) upload->Unmap(0, nullptr);
''' + (('    void update_native_constants() {\n' if replay else '') + ('        '+call+'\n')*(6 if graph else 1))


def build_fixture():
    return ''.join(f'        testProgram(b, target, optimize, .{{\n            .name = "{anchor}",\n        }});\n' for anchor in ('d3d12_native_layout_test','d3d12_frame_leases_test','dxc_runtime_test'))


class Tests(unittest.TestCase):
    def test_native_before_and_after_replay(self):
        for replay in (False, True):
            s = m.renderer(fixture(replay=replay))
            self.assertIn('NativeUploads constantUploads', s)
            self.assertEqual(s.count('constantUploads.write(mapped,'), 1)
            self.assertNotIn('NativeLayout::write(mapped,', s)

    def test_graph(self):
        s = m.renderer(fixture(graph=True), True)
        self.assertEqual(s.count('constantUploads.write(mapped,'), 6)
        self.assertIn('GraphUploads constantUploads', s)
        with self.assertRaises(ValueError):
            m.renderer(fixture(graph=True).replace('GraphLayout::write(mapped,', 'other(', 1), True)

    def test_apply_and_no_partial_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root/'src').mkdir()
            paths = {'src/d3d12_single.h':fixture(replay=True), 'src/d3d12_graph.h':fixture(graph=True), 'build.zig':build_fixture()}
            for name,s in paths.items(): (root/name).write_text(s)
            patch=m.generate(root)
            for name,s in paths.items(): self.assertEqual((root/name).read_text(),s)
            subprocess.run(['git','apply','--check','-'],cwd=root,input=patch,text=True,check=True)
            subprocess.run(['git','apply','-'],cwd=root,input=patch,text=True,check=True)
            self.assertIn('d3d12_dirty_dxc_test', (root/'build.zig').read_text())
            failed=subprocess.run([sys.executable,str(P),str(root)],capture_output=True,text=True)
            self.assertNotEqual(failed.returncode,0)
            self.assertEqual(failed.stdout,'')

if __name__ == '__main__': unittest.main()
