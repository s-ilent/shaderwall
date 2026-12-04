"""Compare raw GPU timing events and JSON counts, including all five pass IDs."""
import csv,json,sys
from pathlib import Path
from collections import Counter
p=sys.argv[1];summary=json.loads(Path(p+'-summary.json').read_text());rows=list(csv.DictReader(open(p+'-frames.csv',newline='')));counts=Counter((int(r['phase']),r['event']) for r in rows)
for i,phase in enumerate(summary['phases']):
    assert counts[i,'present']==phase['presents']
    assert counts[i,'gpu']==phase['gpu_draw_ms']['n']
    for j,stat in enumerate(phase['gpu_pass_ms']):assert counts[i,f'gpu_pass_{j}']==stat['n']
print('PASS: raw present/aggregate/per-pass counts match JSON')
