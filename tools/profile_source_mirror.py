"""Reproducible source-staging I/O microbenchmark; not a Zig build benchmark."""
import argparse
import json
from pathlib import Path
import shutil
import statistics
import tempfile
import time
from verify_source_mirror import Mirror, hash_file


def run(repeats):
    with tempfile.TemporaryDirectory(prefix='sw-mirror-bench-') as tmp:
        root=Path(tmp).resolve(); source=root/'source'; source.mkdir()
        for i in range(1000):
            path=source/f'dir{i//50:02d}'/f'file{i:04d}.h';path.parent.mkdir(exist_ok=True)
            path.write_bytes((f'// file {i}\n'.encode()*256))
        dll=source/'compiler.dll';dll.write_bytes(b'compiler bytes'* (4*1024*1024))
        files=sorted(p for p in source.rglob('*') if p.is_file())
        old=root/'old'; new=root/'new'
        total=sum(p.stat().st_size for p in files)
        def copy_all():
            if old.exists():shutil.rmtree(old)
            for path in files:
                dest=old/path.relative_to(source);dest.parent.mkdir(parents=True,exist_ok=True)
                shutil.copy2(path,dest);hash_file(dest)
        def mirror():
            m=Mirror(source,new)
            for path in files:m.add(path)
            return m.finish()
        mirror();copy_all()
        rows=[]
        for i in range(repeats):
            for name, fn in [('copy-all',copy_all),('content-mirror',mirror)] if i%2==0 else [('content-mirror',mirror),('copy-all',copy_all)]:
                start=time.perf_counter();counts=fn();elapsed=time.perf_counter()-start
                rows.append({'mode':name,'seconds':elapsed,'counts':counts or {'copied':len(files),'bytes_written':total}})
        return {'files':len(files),'input_bytes':total,'repeats':repeats,'runs':rows,
                'median_seconds':{mode:statistics.median(r['seconds'] for r in rows if r['mode']==mode) for mode in ('copy-all','content-mirror')}}

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--repeats',type=int,default=3);a=p.parse_args()
    if a.repeats<1:p.error('positive repeats required')
    print(json.dumps(run(a.repeats),indent=2))
