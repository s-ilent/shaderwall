#!/usr/bin/env python3
"""Create/verify a clean, deterministic Windows candidate ZIP from existing builds.
No downloads, startup registration, installation or executable launch. Python 3.9+.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
import stat
import struct
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
MAX_FILE = 64 * 1024 * 1024
MAX_TOTAL = 128 * 1024 * 1024
EXES = {'ShaderWall.exe': 3, 'ShaderWallStartup.exe': 2, 'ShaderWall.scr': 2, 'ShaderWallSettings.exe': 2}
NOTICES = ('ShaderWallSettings-ImGui-LICENSE.txt',)
LEGACY_DOCS = ('README.md',) + tuple('docs/'+n for n in ('README-0.2.md', 'README-0.3.md', 'README-0.4.md', 'README-0.4-HDR.md', 'README-0.5.md', 'README-0.6.md', 'README-0.6.1.md', 'QUICKSTART.md', 'COMPATIBILITY.md', 'CHANGELOG.md', 'RELEASE-GATES.md', 'SCREENSAVER.md', 'STATIC-SHADERS.md', 'PERFORMANCE.md', 'SETTINGS-EDITOR.md', 'WALLPAPER-LIBRARY.md', 'APPEARANCE.md'))
DOCS = ('README.md', 'LICENSE', 'docs/QUICKSTART.md', 'docs/COMPATIBILITY.md', 'docs/SETTINGS-EDITOR.md',
        'docs/WALLPAPER-LIBRARY.md', 'docs/SCREENSAVER.md', 'docs/DEVELOPMENT.md')
# ABI fixtures stay in the source validation tree, not the distribution.
TEST_SHADERS = frozenset(('abi-test.glsl', 'hdr-abi.glsl', 'hdr-abi.hlsl'))
TOOLS = ('src/gt7_shader.h', 'tools/compile_shader.py', 'tools/pack_wallpaper.py', 'tools/strata_audit.py', 'tools/corpus_check.py')

def digest(b): return hashlib.sha256(b).hexdigest()

def version(root):
    m = re.search(r'^#define SW_VERSION_LABEL "([0-9]+\.[0-9]+\.[0-9]+(?:-rc[0-9]+)?)"$', (root/'src'/'version.h').read_text(), re.M)
    if not m: raise ValueError('Missing candidate version')
    return m.group(1)

def pe_info(b, expected):
    """Read PE headers/import directory; no claim that binary is runnable or safe."""
    def u16(i): return struct.unpack_from('<H',b,i)[0]
    def u32(i): return struct.unpack_from('<I',b,i)[0]
    try:
        if len(b)<64 or b[:2]!=b'MZ': raise ValueError('Not a PE executable')
        p=u32(60)
        if b[p:p+4]!=b'PE\0\0': raise ValueError('Invalid PE signature')
        machine,sections=u16(p+4),u16(p+6); size=u16(p+20); flags=u16(p+22); o=p+24
        if machine!=0x8664 or u16(o)!=0x20b or size<128 or not flags&2 or flags&0x2000: raise ValueError('Expected x64 PE32+ executable')
        subsystem=u16(o+68)
        if subsystem!=expected: raise ValueError('Unexpected PE subsystem')
        if not 0<sections<=96 or o+size+40*sections>len(b): raise ValueError('Invalid sections')
        regions=[]
        for n in range(sections):
            s=o+size+40*n; v,raw_size,raw=u32(s+12),u32(s+16),u32(s+20)
            if raw+raw_size>len(b): raise ValueError('Truncated section')
            regions.append((v,raw_size,raw))
        def offset(rva,n=1):
            for v,length,raw in regions:
                if v<=rva and rva-v+n<=length:return raw+rva-v
            raise ValueError('Import RVA outside file-backed sections')
        imports=[]
        if u32(o+108)>1:
            rva,length=u32(o+120),u32(o+124)
            if rva:
                if length<20: raise ValueError('Invalid import directory')
                terminated=False
                for j in range(min(length//20,4096)):
                    x=offset(rva+j*20,20); row=struct.unpack_from('<IIIII',b,x)
                    if not any(row):terminated=True;break
                    name=offset(row[3]);end=b.find(b'\0',name,min(name+256,len(b)))
                    if end<0:raise ValueError('Invalid import name')
                    dll=b[name:end].decode('ascii').lower()
                    if not re.fullmatch(r'[a-z0-9_.-]+\.dll',dll):raise ValueError('Invalid DLL import')
                    imports.append(dll)
                if not terminated:raise ValueError('Unterminated import directory')
        if not imports: raise ValueError('No normal imports found')
        forbidden=('python','nvml','nvcuda','glslang','spirv','vcruntime','msvcp','ucrtbase','api-ms-win-crt','concrt')
        if any(d.startswith(forbidden) for d in imports):raise ValueError('Unexpected mandatory compiler, vendor or dynamic CRT import: '+', '.join(imports))
        return {'machine':'x64','subsystem':subsystem,'normal_imports':sorted(set(imports))}
    except (struct.error,UnicodeError,IndexError) as e:raise ValueError('Malformed PE headers') from e

def safe_name(name):
    p=PurePosixPath(name)
    return bool(name and p.parts and str(p)==name and not p.is_absolute() and all(x not in ('.','..') and ':' not in x and '\\' not in x and not x.endswith((' ','.')) for x in p.parts))

def read_file(p):
    if p.is_symlink() or not p.is_file() or not 0<p.stat().st_size<=MAX_FILE: raise ValueError('Missing or invalid release file: '+str(p))
    return p.read_bytes()

def create(root,build,out,include_tools=False):
    label=version(root); files={}; infos={}
    for name,subsystem in EXES.items():
        b=read_file(build/name);infos[name]=pe_info(b,subsystem);files[name]=b
    for name in NOTICES: files[name]=read_file(build/name)
    for name in DOCS+('GT7-LICENSE.txt','TOMLPLUSPLUS-LICENSE.txt')+(TOOLS if include_tools else ()):
        files[name]=read_file(root/name)
    for path in sorted((root/'shaders').glob('*')):
        if path.name not in TEST_SHADERS and path.suffix.lower() in (('.hlsl','.glsl','.json') if include_tools else ('.hlsl',)):files['shaders/'+path.name]=read_file(path)
    for name in ('shaders/aurora.hlsl','shaders/hdr-aurora.hlsl'):
        if name not in files:raise ValueError('Missing default shader: '+name)
    meta={'schema':2,'version':label,'status':'candidate-unverified','variant':'with-import-tools' if include_tools else 'runtime','pe':infos,'files':{n:{'bytes':len(b),'sha256':digest(b)} for n,b in sorted(files.items())}}
    files['manifest.json']=(json.dumps(meta,sort_keys=True,indent=2)+'\n').encode()
    if out.exists():raise ValueError('Output already exists; use a new path')
    if sum(map(len,files.values()))>MAX_TOTAL:raise ValueError('Archive size limit')
    # Deterministic ordering and timestamps, not a claim of reproducible MSVC binaries.
    buffer=io.BytesIO()
    with zipfile.ZipFile(buffer,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n,b in sorted(files.items()):
            if not safe_name(n):raise ValueError('Unsafe release name')
            zi=zipfile.ZipInfo(n,(1980,1,1,0,0,0));zi.compress_type=zipfile.ZIP_DEFLATED;zi.create_system=3;zi.external_attr=(stat.S_IFREG|0o644)<<16;z.writestr(zi,b)
    out.parent.mkdir(parents=True,exist_ok=True)
    # Exclusive creation prevents accidentally overwriting an existing candidate.
    with out.open('xb') as f:f.write(buffer.getvalue())
    return meta

def verify(path):
    with zipfile.ZipFile(path) as z:
        entries=z.infolist(); names=[i.filename for i in entries]
        if len(names)>128 or len({n.casefold() for n in names})!=len(names) or not all(safe_name(n) for n in names):raise ValueError('Unsafe or duplicate archive paths')
        if sum(i.file_size for i in entries)>MAX_TOTAL or any(i.file_size>MAX_FILE or i.is_dir() or stat.S_ISLNK(i.external_attr>>16) for i in entries):raise ValueError('Archive size/type limit')
        m=json.loads(z.read('manifest.json'))
        if m['schema'] not in (1,2) or m['status']!='candidate-unverified' or m['variant'] not in ('runtime','with-import-tools'):raise ValueError('Unknown release manifest')
        if set(names)!=set(m['files'])|{'manifest.json'}:raise ValueError('Unexpected or missing files')
        # Both schema-1 inventories stay verifiable; a partial mix does not.
        actual_docs = {n for n in names if n in ('README.md', 'LICENSE') or n.startswith('docs/')}
        legacy = actual_docs == set(LEGACY_DOCS)
        if not legacy and actual_docs != set(DOCS):raise ValueError('Unexpected or missing documentation')
        required=set(EXES)|set(LEGACY_DOCS if legacy else DOCS)|set(NOTICES)|{'shaders/aurora.hlsl','shaders/hdr-aurora.hlsl'}|(set(TOOLS) if m['variant']=='with-import-tools' else set())
        if not required<=set(names):raise ValueError('Missing required files')
        for n in m['files']:
            if n in required:continue
            # The GT7 shader licence ships with the payload but is not required.
            if n in ('GT7-LICENSE.txt','TOMLPLUSPLUS-LICENSE.txt'):continue
            q=PurePosixPath(n)
            if len(q.parts)!=2 or q.parts[0]!='shaders' or (not legacy and q.name in TEST_SHADERS) or q.suffix.lower() not in (('.hlsl','.glsl','.json') if m['variant']=='with-import-tools' else ('.hlsl',)):raise ValueError('Unexpected distribution file: '+n)
        for n,info in m['files'].items():
            b=z.read(n)
            if len(b)!=info['bytes'] or digest(b)!=info['sha256']:raise ValueError('Hash or size mismatch: '+n)
            if n in EXES and pe_info(b,EXES[n])!=m['pe'][n]:raise ValueError('PE metadata mismatch: '+n)
        return m

def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='cmd',required=True)
    c=sub.add_parser('create');c.add_argument('--build',type=Path,default=ROOT);c.add_argument('--out',type=Path,required=True);c.add_argument('--with-import-tools',action='store_true')
    v=sub.add_parser('verify');v.add_argument('archive',type=Path)
    a=p.parse_args()
    try:
        if a.cmd=='create':create(ROOT,a.build,a.out,a.with_import_tools);path=a.out
        else:path=a.archive
        m=verify(path);print(m['version'],m['variant'],len(m['files']),'files; archive SHA256',digest(path.read_bytes()));return 0
    except (OSError,ValueError,KeyError,TypeError,zipfile.BadZipFile) as e:print('Release pack:',e,file=sys.stderr);return 1
if __name__=='__main__':sys.exit(main())
