#!/usr/bin/env python3
"""Compile a local Shadertoy JSON + explicit asset map to self-contained SWP7 or SWP8.
No downloads. All source and textures are supplied locally.
"""
import argparse
from typing import NamedTuple
import os
from pathlib import Path
import re
import struct
import sys
import compile_shader as c
import shader_metadata as m

NAMES = ['Buffer A', 'Buffer B', 'Buffer C', 'Buffer D', 'Image']
FILTERS = {'nearest': 0, 'linear': 1, 'mipmap': 2}
WRAPS = {'clamp': 0, 'repeat': 1}
MAX_PACKAGE = 256 * 1024 * 1024
MAX_FACE = 32 * 1024 * 1024
# Wire IDs are independent of DXGI; keep in sync with swp::Format.
FORMATS = {name: i for i, name in enumerate((
    'rgba32f', 'r8', 'r16f', 'rg8', 'r32f', 'rg16f', 'rgba8',
    'rgb10a2', 'r11g11b10f', 'rg32f', 'rgba16f'))}

class Resource(NamedTuple):
    scale: int = 1000
    format: int = 0
    width: int = 0
    height: int = 0


def resource(source, idx, scales):
    schema, source = m.split_source(source)
    if idx != 4 and schema.wire:
        raise ValueError("Shader input declarations belong on Image")
    d = c.source_declarations(source)
    c.channel_expectations(d)
    d = {name: args for name, args in d.items() if name not in c.CHANNEL_KEYS}
    if idx == 4:
        c.image_hdr(source, allow_channels=True)
        d = {}
    if set(d) - {'format', 'scale', 'size'}:
        raise ValueError('Unknown ShaderWall buffer declaration: ' + ', '.join(sorted(set(d) - {'format', 'scale', 'size'})))
    fmt = 0
    if 'format' in d:
        if len(d['format']) != 1 or d['format'][0] not in FORMATS:
            raise ValueError('Invalid ShaderWall buffer format')
        fmt = FORMATS[d['format'][0]]
    if 'size' in d:
        if 'scale' in d or NAMES[idx] in scales:
            raise ValueError('Fixed size and relative scale are mutually exclusive')
        if len(d['size']) != 2 or any(not re.fullmatch(r'[0-9]{1,5}', x) for x in d['size']):
            raise ValueError('Expected size WIDTH HEIGHT')
        w, h = map(int, d['size'])
        if not 1 <= w <= 16384 or not 1 <= h <= 16384:
            raise ValueError('Fixed buffer dimensions must be 1..16384')
        return Resource(1000, fmt, w, h)
    scale = scales.get(NAMES[idx], 1.0)
    if 'scale' in d:
        if NAMES[idx] in scales or len(d['scale']) != 1:
            raise ValueError('Duplicate or invalid pass scale')
        scale = float(d['scale'][0])
    if type(scale) not in (int, float) or not .1 <= scale <= 1 or idx == 4 and scale != 1:
        raise ValueError('Invalid pass scale')
    return Resource(round(scale * 1000), fmt)


def flag(v):
    if v is True or v == 'true': return 1
    if v is False or v == 'false' or v is None: return 0
    raise ValueError('Invalid Boolean sampler flag')

def parse(obj, asset_map, root, scales):
    if isinstance(obj, dict) and 'Shader' in obj: obj = obj['Shader']
    if isinstance(obj, list) and len(obj) == 1: obj = obj[0]
    if not isinstance(obj, dict) or not isinstance(obj.get('renderpass'), list): raise ValueError('Expected Shadertoy renderpass array')
    by_id, outputs, common = {}, {}, None
    for p in obj['renderpass']:
        if not isinstance(p, dict) or not isinstance(p.get('code'), str): raise ValueError('Invalid pass')
        typ = p.get('type')
        if typ == 'common':
            if common is not None or p.get('inputs'): raise ValueError('Invalid Common pass')
            common = p['code']
            if m.split_source(common)[0].wire or c.source_declarations(common): raise ValueError('ShaderWall declarations belong on individual passes, not Common')
            continue
        if typ == 'image': idx = 4
        elif typ == 'buffer' and p.get('name') in NAMES[:4]: idx = NAMES.index(p['name'])
        else: raise ValueError('Unsupported pass: ' + str(typ))
        if idx in by_id: raise ValueError('Duplicate pass')
        by_id[idx] = p
        if idx != 4:
            out = p.get('outputs', [])
            if len(out) != 1 or 'id' not in out[0]: raise ValueError('Each buffer needs one output ID')
            key = str(out[0]['id'])
            if key in outputs: raise ValueError('Duplicate output ID')
            outputs[key] = idx
    if 4 not in by_id: raise ValueError('Missing Image pass')
    if not isinstance(asset_map,dict): raise ValueError("Asset map must be a JSON object")
    if any(k not in [NAMES[i] for i in by_id] for k in scales): raise ValueError("Scale supplied for a missing pass")
    schema, _ = m.split_source(by_id[4]['code'])
    assets, asset_ids, passes = [], {}, []
    asset_bytes = 16 + 88 * len(by_id) + (4 + len(schema.wire.encode('utf-8')) if schema.wire else 0)  # header and fixed pass records
    for idx,p in sorted(by_id.items()):
        desc = resource(p['code'], idx, scales)
        _, clean_source = m.split_source(p['code'])
        expectations = c.channel_expectations(c.source_declarations(clean_source))
        channels = [(0,0,0,0)] * 4
        inputs=p.get('inputs', [])
        if not isinstance(inputs,list) or not all(isinstance(inp,dict) for inp in inputs): raise ValueError('Invalid inputs array')
        for inp in inputs:
            ch = inp.get('channel'); typ = inp.get('ctype', inp.get('type')); sampler = inp.get('sampler', {})
            if not isinstance(sampler,dict): raise ValueError('Invalid sampler object')
            if type(ch) is not int or not 0 <= ch < 4 or channels[ch][0]: raise ValueError('Invalid or duplicate channel')
            filt = FILTERS.get(sampler.get('filter','linear')); wrap = WRAPS.get(sampler.get('wrap','clamp'))
            if filt is None or wrap is None: raise ValueError('Unsupported sampler filter/wrap')
            flip = flag(sampler.get('vflip',False))
            srgb = flag(sampler.get('srgb',False))
            expectation = expectations.get(ch)
            if typ == 'buffer':
                key = str(inp.get('id'))
                if key not in outputs: raise ValueError('Unresolved buffer ID: '+key)
                # Buffer rows are stored in GLSL logical order, not conventional image order.
                if flip or srgb: raise ValueError('Explicit buffer vflip/sRGB is unsupported')
                if expectation not in (None, 'data'):
                    raise ValueError(f'Channel {ch}: buffer samples are data; colour decoding requires a texture or cubemap')
                channels[ch] = (1,outputs[key],filt,wrap)
            elif typ in ('texture','cubemap'):
                kind = 2 if typ == 'texture' else 3
                key = inp.get('src',inp.get('filepath'))
                entry = asset_map.get(key)
                if entry is None: entry = asset_map.get(str(inp.get('id')))
                if entry is None: raise ValueError('Missing local asset mapping for '+str(key))
                files = [entry] if isinstance(entry,str) else entry
                if not isinstance(files,list) or len(files)!=(1 if kind==2 else 6) or not all(isinstance(x,str) for x in files): raise ValueError('Texture needs one path; cube needs six +X,-X,+Y,-Y,+Z,-Z paths')
                # The header describes what the shader expects to sample.
                # An explicit expectation supersedes the Shadertoy sampler's
                # sRGB flag; an omitted expectation retains its original value.
                # The existing sRGB texture view decodes before filtering.
                if expectation is not None:
                    srgb = int(expectation == 'linear')
                flags = flip | (srgb << 1)
                ident = (kind,flags,tuple(files))
                if ident not in asset_ids:
                    faces=[]
                    asset_bytes += 8
                    for f in files:
                        remaining = MAX_PACKAGE - asset_bytes - 4
                        if remaining <= 0:
                            raise ValueError('Package exceeds 256 MiB')
                        face = c.read_bounded(root/f, min(MAX_FACE, remaining))
                        if not face:
                            raise ValueError('Empty texture asset')
                        asset_bytes += 4 + len(face)
                        faces.append(face)
                    asset_ids[ident]=len(assets);assets.append((kind,flags,faces))
                channels[ch]=(kind,asset_ids[ident],filt,wrap)
            else: raise ValueError('Unsupported channel type: '+str(typ))
        if any(not channels[ch][0] for ch in expectations):
            raise ValueError('ShaderWall channel expectation has no input binding')
        passes.append((idx,desc,channels,wrap_pass(common or '',clean_source,idx,channels,schema)))
    return assets,passes

def wrap_pass(common,source,idx,channels,schema=None):
    for part in (common,source):
        stripped=re.sub(r'/\*.*?\*/|//[^\n]*',' ',re.sub(r'\\\r?\n','',part),flags=re.S)
        if re.search(r'^\s*#\s*(include|version|extension)\b',stripped,re.M): raise ValueError('Unsupported shader directive')
    header=c.HEADER[:c.HEADER.index('const float iChannelTime')]
    header+='''layout(std140, set=0, binding=2) uniform SWChannels {
    vec4 channel_time;
    vec4 channel_resolution[4];
} sw_channels;
#define iChannelTime (float[4](sw_channels.channel_time.x,sw_channels.channel_time.y,sw_channels.channel_time.z,sw_channels.channel_time.w))
#define iChannelResolution (vec3[4](sw_channels.channel_resolution[0].xyz,sw_channels.channel_resolution[1].xyz,sw_channels.channel_resolution[2].xyz,sw_channels.channel_resolution[3].xyz))
layout(location=0) out vec4 sw_color;
'''
    for ch,(kind,*_) in enumerate(channels):
        if kind: header+=f'layout(set=0, binding={3+ch}) uniform sampler{"Cube" if kind==3 else "2D"} iChannel{ch};\n'
    # Buffers are stored with GLSL logical row zero in D3D row zero, so texture()
    # and texelFetch() work without rewriting user source. Image is top-down.
    coord='vec2(gl_FragCoord.x, iResolution.y - gl_FragCoord.y)' if idx==4 else 'gl_FragCoord.xy'
    if schema is not None:
        header += m.glsl_header(schema)
    header += c.COLOR_LIBRARY
    output = 'c'
    if idx == 4:
        expression, library = c.image_output(source, allow_channels=True)
        output = 'vec4(' + expression + ',1.0)'
        header += library
    return header+'\n#line 1 1\n'+common+'\n#line 1 2\n'+source+f'\n#line 1 3\nvoid main() {{ vec4 c=vec4(0,0,0,1); mainImage(c,{coord}); sw_color={output}; }}\n'

def image_hdr(obj):
    if isinstance(obj, dict) and 'Shader' in obj: obj = obj['Shader']
    if isinstance(obj, list) and len(obj) == 1: obj = obj[0]
    return c.image_hdr(m.split_source(next(p['code'] for p in obj['renderpass'] if p['type'] == 'image'))[1], allow_channels=True)


def input_schema(obj):
    if isinstance(obj, dict) and 'Shader' in obj: obj = obj['Shader']
    if isinstance(obj, list) and len(obj) == 1: obj = obj[0]
    if not isinstance(obj, dict) or not isinstance(obj.get('renderpass'), list): raise ValueError('Expected Shadertoy renderpass array')
    images = [p.get('code') for p in obj['renderpass'] if isinstance(p, dict) and p.get('type') == 'image']
    if len(images) != 1 or not isinstance(images[0], str): raise ValueError('Expected one Image pass')
    return m.split_source(images[0])[0]


def encode(assets,passes,hdr=False,schema=None):
    if len(assets)>20 or not 1<=len(passes)<=5: raise ValueError('Package count limit')
    b=bytearray(b'SWP7')
    def append(v):
        if len(v) > MAX_PACKAGE - len(b):
            raise ValueError('Package exceeds 256 MiB')
        b.extend(v)
    def ints(*v): append(struct.pack('<'+'I'*len(v),*v))
    def blob(v):
        ints(len(v))
        append(v)
    ints(len(assets),len(passes),int(hdr))
    for kind,flags,faces in assets:
        ints(kind,flags)
        for f in faces:
            if not 0 < len(f) <= MAX_FACE:
                raise ValueError('Invalid asset face size')
            blob(f)
    for idx,desc,channels,dxbc in passes:
        if not c.valid_dxbc(dxbc) or len(dxbc)>c.MAX_DXBC: raise ValueError('Invalid compiled pass')
        ints(idx,*desc)
        for ch in channels: ints(*ch)
        blob(dxbc)
    if schema is not None and schema.wire:
        if 4 + len(schema.wire.encode('utf-8')) > MAX_PACKAGE - len(b): raise ValueError('Package exceeds 256 MiB')
        return m.add_metadata(bytes(b), schema)
    return b

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('input',type=Path);p.add_argument('-o','--output',type=Path,required=True);p.add_argument('--assets',type=Path,help='JSON map of Shadertoy src/ID to local path(s), relative to map');p.add_argument('--scale',action='append',default=[],help='e.g. "Buffer A=0.5"');p.add_argument('--glslang',default=os.getenv('SHADERWALL_GLSLANG'));p.add_argument('--spirv-cross',default=os.getenv('SHADERWALL_SPIRV_CROSS'));p.add_argument('--compiler',default=os.getenv('SHADERWALL_COMPILE'));p.add_argument('--no-cache',action='store_true');a=p.parse_args()
    try:
        if a.output.suffix.lower()!='.swp' or a.output.resolve()==a.input.resolve(): raise ValueError('Output must be a distinct .swp file')
        scales={}
        for item in a.scale:
            k,v=item.split('=',1)
            if k not in NAMES or k in scales: raise ValueError('Unknown/duplicate pass scale')
            scales[k]=float(v)
        source = c.read_source(a.input)
        obj = {'renderpass':[{'type':'image','code':source}]} if a.input.suffix.lower() == '.glsl' else c.parse_json(source)
        assets,passes=parse(obj,c.parse_json(c.read_source(a.assets)) if a.assets else {},a.assets.parent if a.assets else a.input.parent,scales)
        authored_hdr = image_hdr(obj)
        schema = input_schema(obj)
        tools=[c.resolve('glslangValidator',a.glslang),c.resolve('spirv-cross',a.spirv_cross),c.resolve('ShaderWallCompile.exe',a.compiler)]
        compiled=[]
        cache = None if a.no_cache else c.default_cache()
        metadata = c.compiler_metadata(tools)
        for idx,desc,channels,wrapped in passes:
            _, bytecode = c.compile_bytes(wrapped, cache, tools, metadata=metadata, **({'input_schema': schema} if schema.wire else {}))
            compiled.append((idx,desc,channels,bytecode))
        c.atomic_write(a.output,encode(assets,compiled,authored_hdr,schema));print('Wrote',a.output,'with',len(compiled),'passes and',len(assets),'assets');return 0
    except (OSError,ValueError,TypeError,KeyError,AttributeError,c.subprocess.SubprocessError) as e:
        print('ShaderWall packer:',e,file=sys.stderr);return 1
if __name__=='__main__':sys.exit(main())
