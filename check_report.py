"""Validate synthetic output from report_test; not a GPU measurement."""
import csv
import json
import sys
from pathlib import Path
p = sys.argv[1]
d = json.loads(Path(p + '-summary.json').read_text())
assert d['complete'] and d['output_width'] == 3840
assert d['shader_path'] == 'a\\b".hlsl'
assert [v['watts'] for v in d['bracketed_power_deltas']] == [3, 3]
assert d['phases'][1]['gpu_draw_ms']['mean'] == .04
assert d['phases'][0]['gpu_draw_ms']['mean'] is None
assert len(d['delta_by_config']) == 2
assert all(x['watts']['mean'] == 3 for x in d['delta_by_config'])
for suffix, n in [('-frames.csv', 4), ('-telemetry.csv', 15)]:
    with open(p + suffix, newline='') as f:
        rows = list(csv.reader(f))
    assert len(rows) == n + 1
    assert all(len(x) == len(rows[0]) for x in rows)
print('JSON/CSV serialization and delta integration passed')
