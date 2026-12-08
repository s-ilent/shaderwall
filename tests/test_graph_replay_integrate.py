"""Focused generator fixtures. Literal anchors are extracted from each transform;
this checks composability and failure on drift, not a native checkout build.
"""
import ast
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / 'tools/graph_replay_integrate.py'
spec = importlib.util.spec_from_file_location('integrate', SCRIPT)
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def fixture(fn):
    node = next(n for n in ast.parse(SCRIPT.read_text()).body if isinstance(n, ast.FunctionDef) and n.name == fn.__name__)
    anchors = []
    for n in sorted((n for n in ast.walk(node) if hasattr(n, "lineno")), key=lambda n: n.lineno):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and n.func.id == 'one':
            a = n.args[1]
            if isinstance(a, ast.Constant): anchors.append(a.value)
            elif isinstance(a, ast.Name):
                anchors.append(next(x.value.value for x in node.body if isinstance(x, ast.Assign) and isinstance(x.targets[0], ast.Name) and x.targets[0].id == a.id))
            else: raise AssertionError(ast.dump(a))
    return '\n// gap\n'.join(anchors) + '\n'


class Integration(unittest.TestCase):
    def test_all_transforms(self):
        for path, fn in m.TRANSFORMS.items():
            with self.subTest(path=path):
                old = fixture(fn)
                new = fn(old)
                self.assertNotEqual(new, old)
                with self.assertRaises(ValueError): fn(new)

    def test_missing_or_duplicate(self):
        for fn in m.TRANSFORMS.values():
            with self.subTest(fn=fn.__name__):
                with self.assertRaises(ValueError): fn('')
                old = fixture(fn)
                with self.assertRaises(ValueError): fn(old + old)

    def test_existing_signatures_untouched(self):
        old = fixture(m.graph)
        for additional in ('\n#include "d3d12_root11.h"\n', '\nGraphLayout::write(mapped, slot, p.id, 0, &data, sizeof(data));\n'):
            self.assertIn(additional, m.graph(old+additional))


if __name__ == '__main__':
    unittest.main()
