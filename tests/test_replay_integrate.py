"""Portable checks for fail-closed integration, not Windows compilation."""
import importlib.util
import pathlib
import tempfile
import unittest

P = pathlib.Path(__file__).resolve().parents[1]/'tools'/'replay_integrate.py'
spec = importlib.util.spec_from_file_location('replay_integrate', P)
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)

class TestIntegration(unittest.TestCase):
    def test_unique_anchor(self):
        self.assertEqual(m.replace('a b c','b','d'),'a d c')
        for x in ('a c','b b'):
            with self.assertRaises(ValueError):
                m.replace(x,'b','d')

    def test_timing_edit(self):
        a='    int start(ID3D12GraphicsCommandList* list) {\n'
        b=m.timing(a)
        self.assertIn('int start_fixed(',b)
        self.assertIn('!slots[index].fence',b)
        with self.assertRaises(ValueError):
            m.timing(b)

    def test_generator_does_not_modify(self):
        original=m.EDITS
        try:
            m.EDITS={'a':lambda s:m.replace(s,'before','after'),'b':lambda s:m.replace(s,'old','new')}
            with tempfile.TemporaryDirectory() as d:
                root=pathlib.Path(d)
                (root/'a').write_text('before\n')
                (root/'b').write_text('old\n')
                result=m.generate(root)
                self.assertIn('+after',result)
                self.assertIn('+new',result)
                self.assertEqual((root/'a').read_text(),'before\n')
                (root/'b').write_text('bad\n')
                with self.assertRaises(ValueError):m.generate(root)
                self.assertEqual((root/'a').read_text(),'before\n')
        finally:m.EDITS=original

if __name__=='__main__':unittest.main()
