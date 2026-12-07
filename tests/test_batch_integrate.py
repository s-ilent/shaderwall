import ast
import importlib.util
import pathlib
import unittest

path = pathlib.Path(__file__).resolve().parents[1] / 'tools' / 'batch_integrate.py'
spec = importlib.util.spec_from_file_location('batch_integrate', path)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

class Integration(unittest.TestCase):
    def test_each_transform(self):
        # Focused fixture of literal anchors, in transform order. Native syntax
        # and full-checkout integration are separate acceptance gates.
        tree = ast.parse(path.read_text())
        for node in tree.body:
            if not isinstance(node, ast.FunctionDef) or node.name not in ('single','multi','build','native'):
                continue
            anchors = [ast.literal_eval(stmt.value) for stmt in node.body if isinstance(stmt, ast.Assign) and len(stmt.targets)==1 and isinstance(stmt.targets[0], ast.Name) and stmt.targets[0].id=='a']
            before = '\n// fixture boundary\n'.join(anchors) + '\n'
            transform = getattr(mod,node.name)
            with self.subTest(transform=node.name):
                after=transform(before)
                self.assertNotEqual(before,after)
                for a in anchors:
                    with self.assertRaises(ValueError): transform(before.replace(a,'// missing anchor',1))
                    with self.assertRaises(ValueError): transform(before+'\n'+a)
                if node.name=='multi':
                    self.assertIn('WaitForSingleObject(stopEvent, 0)',after)
                    self.assertIn('MultiRenderer::submit_batch(items, group.count)',after)
                    self.assertIn('finish_draw(*p, now)',after)
                if node.name=='native': self.assertIn('Batch fence differs',after)
    def test_empty(self):
        for transform in mod.TRANSFORMS.values():
            with self.assertRaises(ValueError): transform('')

if __name__ == '__main__': unittest.main()
