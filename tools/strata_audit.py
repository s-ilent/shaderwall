#!/usr/bin/env python3
"""Inspect local Strata library; optionally compile supported single-pass entries.
Python 3.11+, no network or wallpaper execution. Copy into ShaderWall tools/.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import struct
import sys
import tomllib

TARGETS = ('dual-radial-gradient-blend', 'ps3-background', 'winamp-wave')
DYNAMIC = ('iTime','iTimeDelta','iFrame','iFrameRate','iDate','iMouse','iChannelTime','iSampleRate')

def hash_bytes(b): return hashlib.sha256(b).hexdigest()
def plausible_dxbc(b):
    if len(b)<36 or b[:4]!=b"DXBC": return False
    size,count=struct.unpack_from("<II",b,24)
    if size!=len(b) or not 0<count<=(len(b)-32)//4: return False
    for i in range(count):
        off,=struct.unpack_from("<I",b,32+i*4)
        if off<32+4*count or off+8>len(b): return False
        n,=struct.unpack_from("<I",b,off+4)
        if off+8+n>len(b): return False
    return True

def strip_comments(s):
    # Splice escaped newlines before stripping comments, as the preprocessor does.
    return re.sub(r'/\*.*?\*/|//[^\n]*', ' ', re.sub(r'\\\r?\n', '', s), flags=re.S)

def analyze(code):
    s = strip_comments(code)
    ids = set(re.findall(r'\b[A-Za-z_]\w*\b', s))
    dynamic = sorted(ids.intersection(DYNAMIC))
    channels = sorted(ids.intersection('iChannel'+str(i) for i in range(4)))
    # Not a proof of independence: macros, includes, uniforms and input bindings
    # can hide dependencies. Never use the result to change runtime scheduling.
    directives = sorted(set(re.findall(r'^\s*#\s*(\w+)',s,re.M)))
    return dict(dynamic_tokens=dynamic, channel_tokens=channels,
                loop_tokens=len(re.findall(r'\b(?:for|while|do)\b',s)),
                texture_tokens=len(re.findall(r'\b(?:texture\w*|texelFetch\w*)\s*\(',s)),
                directives=directives, static_candidate=not(dynamic or channels or directives))

def local_child(root, name):
    if not isinstance(name,str) or not name: raise ValueError('Missing source path')
    p = (root / name).resolve()
    if not p.is_relative_to(root.resolve()) or not p.is_file():
        raise ValueError('Source missing or outside wallpaper directory: '+name)
    if p.stat().st_size > 4*1024*1024: raise ValueError('Source exceeds size limit')
    return p

def inspect(folder):
    manifest = local_child(folder,'manifest.toml')
    raw = manifest.read_bytes(); data = tomllib.loads(raw.decode('utf-8-sig'))
    w = data['wallpaper']; targets = data['render_targets']; passes = w['passes']
    if not isinstance(passes,list) or not passes or not all(isinstance(x,str) for x in passes) or len(set(passes))!=len(passes): raise ValueError('Invalid passes')
    row = dict(slug=folder.name,name=w.get('name'),author=w.get('author'),source_url=w.get('source_url'),manifest_sha256=hash_bytes(raw),passes=passes,sources=[],bindings=[])
    codes = {}
    for name in passes:
        t=targets[name]; p=local_child(folder,t['source']); b=p.read_bytes(); code=b.decode('utf-8-sig'); codes[name]=code
        row['sources'].append(dict(pass_name=name,path=str(p.relative_to(folder.resolve())),sha256=hash_bytes(b),bytes=len(b),**analyze(code)))
        bindings=t.get('bindings',[])
        if not isinstance(bindings,list) or not all(isinstance(x,dict) for x in bindings): raise ValueError('Invalid bindings')
        row['bindings'] += [dict(pass_name=name,**x) for x in bindings]
    # Be deliberately strict: no silent replacement of audio, texture or feedback.
    if row['bindings']:
        row['status']='requires-bindings'; row['reason']=', '.join(sorted(set(str(x.get('type','unknown')) for x in row['bindings'])))
    elif passes not in (['image'],['common','image'],['image','common']):
        row['status']='requires-graph';row['reason']='Use SWP importer for multipass'
    elif any(s['channel_tokens'] for s in row['sources']):
        row['status']='requires-bindings';row['reason']='Undeclared iChannel reference'
    else:
        row['status']='eligible';row['static_candidate']=all(s['static_candidate'] for s in row['sources'])
    return row,codes

def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('library',type=Path);p.add_argument('--out',type=Path,required=True);p.add_argument('--all',action='store_true');p.add_argument('--slug',action='append');p.add_argument('--compile',action='store_true');p.add_argument('--compiler',type=Path,default=Path(__file__).with_name('compile_shader.py'));a=p.parse_args(argv)
    library=a.library.resolve(); base=library/'shader-library'
    if not base.is_dir(): p.error('Expected Strata library root containing shader-library')
    if a.compile and not a.compiler.is_file(): p.error('Locate compile_shader.py with --compiler')
    slugs=sorted(x.name for x in base.iterdir() if x.is_dir()) if a.all else (a.slug or TARGETS)
    if any(not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_-]*',x) for x in slugs) or len(set(slugs))!=len(slugs): p.error('Invalid or duplicate slug')
    out=a.out.resolve()
    if out.is_relative_to(library): p.error('Output must be outside library')
    out.mkdir(parents=True,exist_ok=False)
    rows=[]
    for slug in slugs:
        try:
            folder=(base/slug).resolve()
            if not folder.is_relative_to(base.resolve()): raise ValueError('Wallpaper directory escapes library')
            row,codes=inspect(folder)
            if row['status']=='eligible':
                d=out/slug;d.mkdir(); src=d/'source.json'
                # Preserve exact decoded shader text and attribution. No code rewriting.
                src.write_text(json.dumps({'Shader':{'info':{k:row[k] for k in ('name','author','source_url')},'renderpass':[{'type':n,'code':codes[n],'inputs':[]} for n in ('common','image') if n in codes]}},ensure_ascii=False,indent=2),encoding='utf-8')
                if a.compile:
                    try:
                        result=subprocess.run([sys.executable,str(a.compiler.resolve()),str(src),'-o',str(d/'shader.dxbc')],capture_output=True,timeout=160)
                        (d/'compile.log').write_bytes(result.stdout+b'\n'+result.stderr)
                        artifact=d/'shader.dxbc'
                        row['status']='compiled' if result.returncode==0 and artifact.is_file() and plausible_dxbc(artifact.read_bytes()) else 'compile-failed'
                        row['exit_code']=result.returncode
                        if row['status']=='compiled': row['dxbc_sha256']=hash_bytes(artifact.read_bytes())
                    except subprocess.TimeoutExpired as e:
                        (d/'compile.log').write_bytes((e.stdout or b'')+b'\n'+(e.stderr or b''));row['status']='compile-timeout'
                row['source_json_sha256']=hash_bytes(src.read_bytes())
                if row['status']=='compiled': row['benchmark_args']=['--shader',str(d/'shader.dxbc'),'--benchmark','--fps','20','--scale','0.5','--output',str(d/'benchmark')]
        except (OSError,ValueError,TypeError,KeyError,AttributeError) as e:
            row=dict(slug=slug,status='invalid-or-missing',reason=str(e))
        rows.append(row); print(slug,row['status'],row.get('reason',''))
    index=library/'index.toml'
    report=dict(schema=1,library=str(library),index_sha256=hash_bytes(index.read_bytes()) if index.is_file() else None,compile_requested=a.compile,results=rows)
    (out/'audit.json').write_text(json.dumps(report,indent=2,ensure_ascii=False),encoding='utf-8')
    return int(any(r['status'] in ('compile-failed','compile-timeout','invalid-or-missing') for r in rows))
if __name__=='__main__':sys.exit(main())
