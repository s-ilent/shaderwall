#!/usr/bin/env python3
"""Create/verify a deterministic Windows ZIP from a staged ShaderWall tree.

No downloads, startup registration, installation or executable launch.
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
import tomllib
import zipfile
import catalog_check
from dxc_distribution import DXC_FILES, check_dxc_bundle

ROOT = Path(__file__).resolve().parents[1]
MAX_FILE = 64 * 1024 * 1024
MAX_TOTAL = 128 * 1024 * 1024
# Released at the package root beside the executable; authored under shaders/.
CATALOG = 'defaults.toml'
CATALOG_SOURCE = 'shaders/defaults.toml'
# Historical payload identities, shipped beside the catalogue so adoption still
# recognises an untouched legacy copy after a bundled shader changes.
HISTORY = 'payload-history.toml'
HISTORY_SOURCE = 'shaders/payload-history.toml'
EXES = {'ShaderWall.exe': 3, 'ShaderWallStartup.exe': 2, 'ShaderWall.scr': 2, 'ShaderWallSettings.exe': 2,
        'ShaderWallCompile.exe': 3}
# The redistributable HLSL compiler the renderer and the build tooling share.
# Shipping it is what removes the fxc.exe and Windows SDK requirement.
COMPILER_DLL = 'd3dcompiler_47.dll'
NOTICES = ('ShaderWallSettings-ImGui-LICENSE.txt', 'ShaderWallSettings-dp_intl-LICENSE.txt')
LEGACY_DOCS = ('README.md',) + tuple('docs/'+n for n in ('README-0.2.md', 'README-0.3.md', 'README-0.4.md', 'README-0.4-HDR.md', 'README-0.5.md', 'README-0.6.md', 'README-0.6.1.md', 'QUICKSTART.md', 'COMPATIBILITY.md', 'CHANGELOG.md', 'RELEASE-GATES.md', 'SCREENSAVER.md', 'STATIC-SHADERS.md', 'PERFORMANCE.md', 'SETTINGS-EDITOR.md', 'WALLPAPER-LIBRARY.md', 'APPEARANCE.md'))
DOCS = ('README.md', 'LICENSE', 'docs/QUICKSTART.md', 'docs/COMPATIBILITY.md', 'docs/SETTINGS-EDITOR.md',
        'docs/WALLPAPER-LIBRARY.md', 'docs/SCREENSAVER.md', 'docs/DEVELOPMENT.md',
        'docs/LOCALISATION-FOUNDATION.md',
        'GT7-LICENSE.txt', 'TOMLPLUSPLUS-LICENSE.txt')
# ABI fixtures stay in the source validation tree, not the distribution.
TEST_SHADERS = frozenset(('abi-test.glsl', 'hdr-abi.glsl', 'hdr-abi.hlsl'))
TOOLS = ('src/gt7_shader.h', 'tools/compile_shader.py', 'tools/pack_wallpaper.py', 'tools/shader_metadata.py', 'tools/strata_audit.py', 'tools/corpus_check.py')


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
        # UCRT API sets are Windows components on the supported Windows 10+ baseline; compiler runtimes remain barred.
        forbidden=('python','nvml','nvcuda','glslang','spirv','vcruntime','msvcp','concrt')
        if any(d.startswith(forbidden) for d in imports):raise ValueError('Unexpected mandatory compiler, vendor or dynamic CRT import: '+', '.join(imports))
        return {'machine':'x64','subsystem':subsystem,'normal_imports':sorted(set(imports))}
    except (struct.error,UnicodeError,IndexError) as e:raise ValueError('Malformed PE headers') from e


def safe_name(name):
    p=PurePosixPath(name)
    return bool(name and p.parts and str(p)==name and not p.is_absolute() and all(x not in ('.','..') and ':' not in x and '\\' not in x and not x.endswith((' ','.')) for x in p.parts))


def read_file(p):
    if p.is_symlink() or not p.is_file() or not 0<p.stat().st_size<=MAX_FILE: raise ValueError('Missing or invalid release file: '+str(p))
    return p.read_bytes()


def staged_files(stage):
    files={}
    for path in sorted(stage.rglob('*')):
        if path.is_dir():
            continue
        rel=path.relative_to(stage).as_posix()
        if rel=='manifest.json':
            raise ValueError('Stage must not contain manifest.json')
        files[rel]=read_file(path)
    return files


def read_catalog_text(raw):
    """Structural catalogue checks; the release gate also runs the C++ parser."""
    return catalog_check.python_checks(raw)


def validate_catalog(root, shaders_dir):
    """Apply the production parser to the catalogue that is about to ship.

    Packaging used to accept catalogues the runtime rejects: id syntax and length,
    duplicate titles and filenames, the entry bound, unknown fields and filename
    syntax were all checked only by the C++ parser. Those rules cannot be
    duplicated here without the two drifting apart again, so the oracle is
    `defaults_config_test.exe`, which already links the real parser. A missing
    oracle is reported as unavailable, never as a pass.
    """
    raw=(Path(root)/CATALOG_SOURCE).read_bytes()
    payloads={name:(Path(root)/'shaders'/name).read_bytes() for name in catalog_check.python_checks(raw)['files'] if (Path(root)/'shaders'/name).is_file()}
    return catalog_check.validate(root,raw,payloads)

def read_catalog(path):
    """Parse the shipped shader catalogue for packaging checks.

    The application applies the full schema; here the point is that a release
    cannot ship a catalogue naming files it did not include.
    """
    try:
        return read_catalog_text(path.read_bytes())
    except OSError as e:
        raise ValueError(f'Cannot read shader catalogue {path}: {e}') from e


def catalog_payloads(stage, names):
    """The bytes a staged tree would ship for the files a catalogue names."""
    stage=Path(stage)
    payloads={}
    for name in names:
        path=stage/'shaders'/name
        if path.is_file():
            payloads[name]=path.read_bytes()
    return payloads


def check_stage_catalog(stage):
    """Validate a staged catalogue through the production parser.

    The catalogue ships at the package root while its payloads sit under
    `shaders`, so the payload bytes are passed explicitly and mirrored into the
    temporary directory the oracle reads.
    """
    stage=Path(stage)
    catalog=stage/CATALOG
    if not catalog.is_file():
        return
    try:
        result=catalog_check.validate(ROOT,catalog.read_bytes(),catalog_payloads(stage,catalog_payload_names(stage)))
    except ValueError as e:
        raise ValueError(f'Invalid shader catalogue: {e}') from e
    if result['oracle']=='unavailable':
        raise ValueError('The bundled catalogue could not be validated: build defaults_config_test.exe (build.cmd) so the release gate runs the production parser')


def catalog_payload_names(stage):
    """The filenames a staged catalogue names, read structurally."""
    raw=(Path(stage)/CATALOG).read_bytes()
    return catalog_check.python_checks(raw)['files']


def catalog_shaders(files, required):
    """Require every shader the shipped catalogue names.

    A schema-1 archive predates the catalogue and keeps its historical pair, so
    only schema-2 packaging can assert the catalogue's own file list.
    """
    if CATALOG not in files:
        required |= {'shaders/aurora.hlsl', 'shaders/hdr-aurora.hlsl'}
        return
    try:
        catalog = read_catalog_text(files[CATALOG])
    except ValueError as e:
        raise ValueError(f'Invalid shader catalogue: {e}') from e
    required |= {'shaders/' + name for name in catalog['files']}


def allowed_shader(rel, variant, allow_test=False):
    p=PurePosixPath(rel)
    if len(p.parts)!=2 or p.parts[0]!='shaders' or (p.name in TEST_SHADERS and not allow_test):
        return False
    return p.suffix.lower() in (('.hlsl','.glsl','.json') if variant=='with-import-tools' else ('.hlsl',))


def create(stage, out, variant=None):
    stage=Path(stage)
    if not stage.is_dir(): raise ValueError('Stage directory does not exist: '+str(stage))
    label=version(ROOT)
    suffix='-import' if variant=='import' else ''
    inferred='import' if (stage/'tools').is_dir() else 'runtime'
    if variant is not None and variant!=inferred:
        raise ValueError('Stage variant does not match its contents')
    variant=inferred
    expected=f'ShaderWall-{label}-win-x64'+('-import' if variant=='import' else '')
    if stage.name!=expected:
        raise ValueError(f'Stage directory must be named {expected}')
    files=staged_files(stage)
    required=set(EXES)|set(DOCS)|set(NOTICES)|{CATALOG,HISTORY,COMPILER_DLL}|(set(TOOLS) if variant=='import' else set())
    required |= check_dxc_bundle(files)
    catalog_shaders(files, required)
    # The identical bytes are validated through the runtime parser, so a package
    # cannot pass packaging with a catalogue the application would reject.
    check_stage_catalog(stage)
    missing=required-set(files)
    if missing: raise ValueError('Missing required files: '+', '.join(sorted(missing)))
    def family(n):
        # Compiled catalogues are produced by stage.py from the PO sources, so any
        # tag is expected; anything else under locales/ is not.
        return n.startswith('locales/') and n.endswith('.mo') and n.count('/') == 1
    unexpected=[n for n in files if n not in required and not allowed_shader(n,'with-import-tools' if variant=='import' else 'runtime') and not family(n)]
    if unexpected: raise ValueError('Unexpected distribution file: '+unexpected[0])
    if sum(map(len,files.values()))>MAX_TOTAL:raise ValueError('Archive size limit')
    infos={name:pe_info(files[name],subsystem) for name,subsystem in EXES.items()}
    meta={'schema':2,'version':label,'status':'candidate-unverified','variant':'with-import-tools' if variant=='import' else 'runtime','root':stage.name,'pe':infos,'files':{n:{'bytes':len(b),'sha256':digest(b)} for n,b in sorted(files.items())}}
    manifest=(json.dumps(meta,sort_keys=True,indent=2)+'\n').encode()
    if out.exists():raise ValueError('Output already exists; use a new path')
    buffer=io.BytesIO()
    with zipfile.ZipFile(buffer,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n,b in sorted(files.items()):
            name=stage.name+'/'+n
            if not safe_name(n) or not safe_name(stage.name):raise ValueError('Unsafe release name')
            zi=zipfile.ZipInfo(name,(1980,1,1,0,0,0));zi.compress_type=zipfile.ZIP_DEFLATED;zi.create_system=3;zi.external_attr=(stat.S_IFREG|0o644)<<16;z.writestr(zi,b)
        zi=zipfile.ZipInfo(stage.name+'/manifest.json',(1980,1,1,0,0,0));zi.compress_type=zipfile.ZIP_DEFLATED;zi.create_system=3;zi.external_attr=(stat.S_IFREG|0o644)<<16;z.writestr(zi,manifest)
    out.parent.mkdir(parents=True,exist_ok=True)
    # Exclusive creation prevents accidentally overwriting an existing candidate.
    with out.open('xb') as f:f.write(buffer.getvalue())
    return meta


def verify(path):
    with zipfile.ZipFile(path) as z:
        entries=z.infolist(); names=[i.filename for i in entries]
        if len(names)>128 or len({n.casefold() for n in names})!=len(names) or not all(safe_name(n) for n in names):raise ValueError('Unsafe or duplicate archive paths')
        if sum(i.file_size for i in entries)>MAX_TOTAL or any(i.file_size>MAX_FILE or i.is_dir() or stat.S_ISLNK(i.external_attr>>16) for i in entries):raise ValueError('Archive size/type limit')
        if 'manifest.json' in names:
            root='';logical={n:n for n in names if n!='manifest.json'}
        else:
            roots={n.split('/',1)[0] for n in names}
            if len(roots)!=1:raise ValueError('Archive must have one top-level folder')
            root=roots.pop();logical={n[len(root)+1:]:n for n in names if n!=root+'/manifest.json'}
            if root+'/manifest.json' not in names:raise ValueError('Missing package manifest')
        manifest_name=(root+'/' if root else '')+'manifest.json'
        m=json.loads(z.read(manifest_name))
        if m.get('schema')==1:
            if root:raise ValueError('Schema 1 archive must be flat')
        elif m.get('schema')==2:
            if root and m.get('root')!=root:raise ValueError('Manifest root does not match archive')
            if not root and m.get('root') not in (None,''):raise ValueError('Manifest root does not match archive')
        else:raise ValueError('Unknown release manifest')
        if m['status']!='candidate-unverified' or m['variant'] not in ('runtime','with-import-tools'):raise ValueError('Unknown release manifest')
        if set(logical)!=set(m['files']):raise ValueError('Unexpected or missing files')
        actual_docs={n for n in logical if n in ('README.md','LICENSE','GT7-LICENSE.txt','TOMLPLUSPLUS-LICENSE.txt') or n.startswith('docs/')}
        legacy=actual_docs==set(LEGACY_DOCS)
        if not legacy and actual_docs!=set(DOCS):raise ValueError('Unexpected or missing documentation')
        required=set(EXES)|set(LEGACY_DOCS if legacy else DOCS)|set(NOTICES)|(set(TOOLS) if m['variant']=='with-import-tools' else set())
        # Schema 1 predates the shared compiler, its DLL and the payload history.
        # Those files are optional there: an old archive never shipped them, and
        # one built from the current tree may still contain them.
        optional=set()
        if m['schema']==1:
            optional={'ShaderWallCompile.exe',COMPILER_DLL,HISTORY}
            required-=optional
        else:required|={COMPILER_DLL,HISTORY}
        # A schema-1 archive predates the catalogue; verify still accepts its
        # historical pair. Schema-2 archives must carry the catalogue itself.
        if m['schema']==1:
            required|={'shaders/aurora.hlsl','shaders/hdr-aurora.hlsl'}
        else:
            required.add(CATALOG)
            catalog_shaders({n:z.read(logical[n]) for n in logical if n==CATALOG}, required)
        required |= check_dxc_bundle({n:z.read(logical[n]) for n in DXC_FILES if n in logical})
        if not required<=set(logical):raise ValueError('Missing required files')
        for n in logical:
            if n in required or n in optional:continue
            if not allowed_shader(n,m['variant'],allow_test=legacy):raise ValueError('Unexpected distribution file: '+n)
        for n,info in m['files'].items():
            b=z.read(logical[n])
            if len(b)!=info['bytes'] or digest(b)!=info['sha256']:raise ValueError('Hash or size mismatch: '+n)
            if n in EXES and pe_info(b,EXES[n])!=m['pe'][n]:raise ValueError('PE metadata mismatch: '+n)
        return m


def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='cmd',required=True)
    c=sub.add_parser('create');c.add_argument('--stage',type=Path,required=True);c.add_argument('--out',type=Path,required=True);c.add_argument('--variant',choices=('runtime','import'))
    v=sub.add_parser('verify');v.add_argument('archive',type=Path)
    a=p.parse_args()
    try:
        if a.cmd=='create':create(a.stage,a.out,a.variant);path=a.out
        else:path=a.archive
        m=verify(path);print(m['version'],m['variant'],len(m['files']),'files; archive SHA256',digest(path.read_bytes()));return 0
    except (OSError,ValueError,KeyError,TypeError,zipfile.BadZipFile) as e:print('Release pack:',e,file=sys.stderr);return 1


if __name__=='__main__':
    sys.exit(main())
