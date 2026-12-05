#!/usr/bin/env python3
"""Audit or compile a local shader corpus. Never renders shaders or fetches assets.
JSON asset maps are adjacent <stem>.assets.json files, relative to the map.
"""
import argparse
import contextlib
import hashlib
import json
from pathlib import Path
import sys
import compile_shader as c
import pack_wallpaper as p

MAX_SOURCE=4*1024*1024

def sha(b):return hashlib.sha256(b).hexdigest()

def inspect(path, hdr=False):
    raw=c.read_bounded(path, MAX_SOURCE);text=raw.decode('utf-8-sig');kind=path.suffix.lower()
    if kind=='.glsl':return 'single',[],[(4,1000,[],c.wrap(text,'glsl',hdr))],sha(raw),None
    obj=c.parse_json(text)
    shader=obj.get('Shader',obj) if isinstance(obj,dict) else obj
    if isinstance(shader,list) and len(shader)==1:shader=shader[0]
    if not isinstance(shader,dict) or not isinstance(shader.get('renderpass'),list):raise ValueError('Expected Shadertoy renderpass array')
    passes=shader['renderpass'];graph=False
    for item in passes:
        if not isinstance(item,dict):raise ValueError('Invalid pass')
        typ=item.get('type')
        if typ not in ('image','common','buffer'):raise NotImplementedError('Unsupported pass: '+str(typ))
        inputs=item.get('inputs',[])
        if not isinstance(inputs,list) or not all(isinstance(i,dict) for i in inputs):raise ValueError('Invalid inputs array')
        for i in inputs:
            channel=i.get('ctype',i.get('type'))
            if channel not in ('texture','cubemap','buffer'):raise NotImplementedError('Unsupported channel: '+str(channel))
        graph=graph or typ=='buffer' or bool(inputs)
    if not graph:return 'single',[],[(4,1000,[],c.wrap(text,'json',hdr))],sha(raw),None
    asset_file=path.with_suffix('.assets.json')
    asset_raw=c.read_bounded(asset_file, c.MAX_SOURCE) if asset_file.is_file() else None
    assets,passes=p.parse(obj,c.parse_json(asset_raw.decode('utf-8-sig')) if asset_raw else {},path.parent,{},hdr)
    return 'graph',assets,passes,sha(raw),sha(asset_raw) if asset_raw else None

def run(root,out,tools=None,hdr=False):
    root=root.resolve();out=out.resolve()
    if not root.is_dir():raise ValueError('Corpus must be a local directory')
    if out==root or root in out.parents:raise ValueError('Output must be outside corpus')
    paths=sorted(x for x in root.rglob('*') if x.is_file() and x.suffix.lower() in ('.json','.glsl') and not x.name.endswith('.assets.json') and x.resolve().is_relative_to(root))
    if not paths:raise ValueError('No shader inputs found')
    metadata=c.compiler_metadata(tools) if tools else None
    out.mkdir(parents=True,exist_ok=False);rows=[]
    for n,path in enumerate(paths):
        row={'path':path.relative_to(root).as_posix()};rows.append(row)
        try:
            kind,assets,passes,source_hash,asset_map_hash=inspect(path,hdr)
            row.update(kind=kind,source_sha256=source_hash,asset_map_sha256=asset_map_hash,passes=len(passes),assets=[{'kind':k,'flags':f,'sha256':[sha(b) for b in faces]} for k,f,faces in assets],status='wrapper-ready')
        except NotImplementedError as e:row.update(status='unsupported',reason=str(e));continue
        except (OSError,ValueError,TypeError,KeyError,AttributeError) as e:row.update(status='input-error',reason=str(e));continue
        if not tools:continue
        folder=out/f'{n:04d}';folder.mkdir();compiled=[]
        try:
            # No cache: this checks the actual installed compiler pipeline.
            with (folder/'compiler.log').open('w',encoding='utf-8') as log,contextlib.redirect_stdout(log),contextlib.redirect_stderr(log):
                for idx,scale,channels,wrapped in passes:
                    dest=folder/f'pass-{idx}.dxbc';_,bytecode=c.compile_bytes(wrapped,None,tools,metadata=metadata);c.atomic_write(dest,bytecode);compiled.append((idx,scale,channels,bytecode))
            row['bytecode']=[{'pass':i,'file':f'{n:04d}/pass-{i}.dxbc','sha256':sha(b)} for i,s,ch,b in compiled]
            if kind=='graph':
                package=p.encode(assets,compiled,hdr or p.image_hdr(c.parse_json(c.read_source(path))));(folder/'wallpaper.swp').write_bytes(package);row['package_sha256']=sha(package)
            row['status']='compiled'
        except (OSError,ValueError,TypeError,c.subprocess.SubprocessError) as e:row.update(status='compile-failed',reason=str(e))
    report={'schema':1,'root':str(root),'hdr':hdr,'compile_requested':bool(tools),'tools':metadata['tools'] if metadata else [],'rows':rows}
    (out/'corpus.json').write_text(json.dumps(report,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
    return report

def main():
    import os
    a=argparse.ArgumentParser(description=__doc__);a.add_argument('root',type=Path);a.add_argument('--out',type=Path,required=True);a.add_argument('--compile',action='store_true');a.add_argument('--hdr',action='store_true');a.add_argument('--glslang',default=os.getenv('SHADERWALL_GLSLANG'));a.add_argument('--spirv-cross',default=os.getenv('SHADERWALL_SPIRV_CROSS'));a.add_argument('--fxc',default=os.getenv('SHADERWALL_FXC'));o=a.parse_args()
    try:
        tools=[c.resolve('glslangValidator',o.glslang),c.resolve('spirv-cross',o.spirv_cross),c.resolve('fxc.exe',o.fxc)] if o.compile else None
        r=run(o.root,o.out,tools,o.hdr)
        for row in r['rows']:print(row['status'],row['path'],row.get('reason',''))
        return int(any(x['status'] in ('input-error','compile-failed') for x in r['rows']))
    except (OSError,ValueError,TypeError) as e:print('Corpus:',e,file=sys.stderr);return 1
if __name__=='__main__':sys.exit(main())
