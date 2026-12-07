"""Check the shipped graph contract using the actual production packer (no external HLSL compiler required)."""
import json
from pathlib import Path
import unittest
import pack_wallpaper as p
ROOT = Path(__file__).resolve().parents[1]

class CultureTest(unittest.TestCase):
    def test_graph(self):
        obj = json.loads((ROOT/'shaders/culture.json').read_text(encoding='utf-8'))
        assets, passes = p.parse(obj, {}, ROOT/'shaders', {})
        self.assertEqual(assets, [])
        self.assertEqual([x[0] for x in passes], [0,4])
        self.assertEqual(passes[0][1], p.Resource(250,p.FORMATS['rg16f']))
        self.assertEqual(passes[0][2][0], (1,0,0,1))
        self.assertEqual(passes[1][2][0], (1,0,1,1))
        schema = p.input_schema(obj)
        self.assertEqual(len(schema.params), 8)
        self.assertEqual(len(schema.presets), 4)
        self.assertTrue(schema.cursor)
        self.assertFalse(p.image_hdr(obj))
        for _,_,_,source in passes:
            self.assertIn('uniform SWParameters',source)
            self.assertIn('uniform SWCursor',source)
            self.assertIn('uniform sampler2D iChannel0',source)
        self.assertIn('texelFetch(iChannel0',passes[0][3])
        self.assertIn('texture(iChannel0',passes[1][3])

if __name__ == '__main__': unittest.main()
