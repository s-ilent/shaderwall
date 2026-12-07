#!/usr/bin/env python3
"""Windows-only, noninteractive release-candidate gate, isolated source copy.
Runs inherited private/off-screen validators and compiles the original fixture corpus.
No desktop wallpaper attachment, autostart writes, or sign-in testing.

The build tree lives in a persistent workspace that is re-populated from the
working tree on every run, so only content-keyed compiler caches survive between
runs; --cold drops those too.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import tempfile
import tomllib
import shutil
import subprocess
import sys
import time
import release_pack as rp
import imgui_dependency as imgui

ROOT=Path(__file__).resolve().parents[1]

# Compiler tools the validators shell out to. compile_shader.py resolves each
# from its SHADERWALL_* variable before searching PATH, so the gate locates them
# and exports the path rather than requiring a particular shell environment.
def find_tool(env_name, exe):
    """Return an explicit path for exe, or None when it cannot be located.

    An inherited value wins, so a caller can pin a specific SDK. Otherwise the
    usual install roots are searched before falling back to PATH; the Windows SDK
    is not on PATH by default, which is why PATH alone is not enough.
    """
    inherited=os.environ.get(env_name)
    if inherited and Path(inherited).is_file():return inherited
    roots=[Path(os.environ.get('ProgramFiles(x86)','C:/Program Files (x86)'))/'Windows Kits'/'10'/'bin',
           Path(os.environ.get('ProgramFiles','C:/Program Files'))]
    candidates=[]
    for root in roots:
        if root.is_dir():candidates.extend(sorted(root.glob('*/x64/'+exe),reverse=True))
    for extra in ('VULKAN_SDK','VK_SDK_PATH'):
        base=os.environ.get(extra)
        if base and (Path(base)/'Bin'/exe).is_file():candidates.insert(0,Path(base)/'Bin'/exe)
    for candidate in candidates:
        if candidate.is_file():return str(candidate)
    return shutil.which(exe)

def tool_paths():
    return {env:found for env,found in ((name,find_tool(name,exe)) for name,exe in (('SHADERWALL_FXC','fxc.exe'),('SHADERWALL_DXC','dxc.exe'),('SHADERWALL_GLSLANG','glslangValidator.exe'),('SHADERWALL_SPIRV_CROSS','spirv-cross.exe'))) if found}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--workspace',type=Path,default=Path(tempfile.gettempdir())/'shaderwall-gate-workspace',help='persistent build tree and compiler caches; sources are re-copied every run')
    p.add_argument('--cold',action='store_true',help='ignore the compiler cache and build from scratch')
    a=p.parse_args()
    if os.name!='nt':p.error('Windows SDK/runtime required')
    if sys.version_info<(3,11):p.error('Python 3.11+ required for full release gate (Strata TOML audit)')
    out=a.out.resolve()
    workspace=a.workspace.resolve()
    if out.exists():p.error('Output must be a new directory')
    if out==ROOT or ROOT in out.parents:p.error('Output must be outside the source tree')
    if workspace==ROOT or ROOT in workspace.parents:p.error('Workspace must be outside the source tree')
    dependency=ROOT/'third_party'/'imgui'
    try:imgui.verify(dependency)
    except (OSError,ValueError) as e:p.error('Settings editor dependency required: python tools/imgui_dependency.py fetch ('+str(e)+')')
    out.mkdir(parents=True);rows=[];build=workspace/'source';manifest={}
    bin_dir=build/'build'/'bin';val_dir=build/'build'/'validation'
    # The source tree is rebuilt from the working tree on every run, so no stale
    # source, .exe, .obj, report or config artefact survives. Only the compiler
    # caches under the workspace persist, keyed on content; --cold drops them.
    # A previous run can leave the source tree behind with a file still open, for
    # example a compiler job. Deleting a child in that state fails while renaming
    # the parent succeeds, so rename first and fall back to a bounded retry.
    # A crashed run can leave a renamed tree behind; sweep those so a hard kill
    # does not accumulate copies of the source.
    for stale in workspace.glob('source-stale-*') or []:
        shutil.rmtree(stale,ignore_errors=True)
    if build.exists():
        doomed=build.with_name(build.name+'-stale-'+str(os.getpid()))
        shutil.rmtree(doomed,ignore_errors=True)
        try:
            build.rename(doomed)
        except OSError:
            for attempt in range(3):
                shutil.rmtree(build,ignore_errors=True)
                if not build.exists():break
                time.sleep(0.5*2**attempt)
        if build.exists():
            # Report through the normal failure path: an uncaught exception here
            # would leave no gate.json and no status for the caller to read.
            print('Gate: cannot clear the previous source tree at '+str(build)+' (a process still holds it open)',file=sys.stderr)
            (out/'gate.json').write_text(json.dumps({'schema':1,'candidate':rp.version(ROOT),'status':'incomplete-or-failed','steps':[]},indent=2),encoding='utf-8')
            return 1
        shutil.rmtree(doomed,ignore_errors=True)
    build.mkdir(parents=True)
    # Allowlisted source files; no old .exe/.obj/report/config artifacts are ever
    # copied. copy2 keeps mtimes so a content-keyed compiler cache still hits.
    for src in sorted(ROOT.rglob('*')):
        rel=src.relative_to(ROOT)
        if src.is_symlink() or not src.is_file() or any(s in ('__pycache__','.git','validation') for s in rel.parts):continue
        if len(rel.parts)==1 and (src.suffix in ('.h','.cpp','.rc','.cmd','.md','.py','.txt','.zig') or rel.name=='LICENSE') or len(rel.parts)>1 and rel.parts[0] in ('tools','fixtures','shaders','compatibility','src','tests','docs','locales') and src.suffix in ('.py','.json','.glsl','.hlsl','.swg','.png','.ico','.bin','.fixture','.h','.cpp','.rc','.md','.toml','.txt','.po','.mo','.pot'):
            dest=build/rel;dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dest);manifest[rel.as_posix()]=hashlib.sha256(dest.read_bytes()).hexdigest()
    for name in (*imgui.FILES,'manifest.json'):
        src=dependency/name;dest=build/'third_party'/'imgui'/name;dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dest);manifest[dest.relative_to(build).as_posix()]=hashlib.sha256(dest.read_bytes()).hexdigest()
    compiler = Path('third_party/d3dcompiler/d3dcompiler_47.dll')
    compiler_dest = build / compiler
    compiler_dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / compiler, compiler_dest)
    manifest[compiler.as_posix()] = hashlib.sha256(compiler_dest.read_bytes()).hexdigest()
    rel = Path('third_party/tomlplusplus/toml.hpp')
    src = ROOT / rel
    dest = build / rel
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dest)
    manifest[rel.as_posix()] = hashlib.sha256(dest.read_bytes()).hexdigest()
    # Vendored gettext runtime. Copied explicitly because third_party is outside
    # the allowlisted product source roots, and hashed so the gate records exactly
    # which pinned sources it compiled.
    for extra in sorted((ROOT/'third_party'/'dp_intl').rglob('*')):
        if not extra.is_file():continue
        rel = extra.relative_to(ROOT)
        dest = build / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(extra, dest)
        manifest[rel.as_posix()] = hashlib.sha256(dest.read_bytes()).hexdigest()
    (out/'source-hashes.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
    env=os.environ.copy();env['SHADERWALL_PYTHON']=sys.executable
    env.update(tool_paths())
    env['LOCALAPPDATA']=str(out/'isolated-localappdata');Path(env['LOCALAPPDATA']).mkdir()
    # The gate builds and packages into its own tree. Staging into an install
    # directory is never part of it, even inside the isolated LOCALAPPDATA.
    env['SHADERWALL_NO_INSTALL']='1'
    # Keep the caches outside the re-copied source tree. LOCALAPPDATA stays
    # isolated so the binaries still write config only into the throwaway tree.
    env['ZIG_LOCAL_CACHE_DIR']=str(workspace/'zig-cache')
    env['ZIG_GLOBAL_CACHE_DIR']=str(workspace/'zig-global')
    reused=bool((workspace/'zig-cache').is_dir()) and not a.cold
    if a.cold:
        for stale in ('zig-cache','zig-global'):
            shutil.rmtree(workspace/stale,ignore_errors=True)
    def save():
        (out/'gate.json').write_text(json.dumps({'schema':1,'candidate':rp.version(ROOT),'os':platform.platform(),'python':sys.version,'cache':{'workspace':str(workspace),'reused':reused,'cold':a.cold},'steps':rows,'status':'offscreen-pass-only' if rows and all(x['exit']==0 for x in rows) and rows[-1]['name']=='verify-package' else 'incomplete-or-failed'},indent=2),encoding='utf-8')
    def step(name,args,timeout=900,cwd=build):
        start=time.monotonic();log=out/(name+'.log');code=-1
        with log.open('wb') as f:
            try:code=subprocess.run(list(map(str,args)),cwd=cwd,env=env,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
            except (OSError,subprocess.TimeoutExpired) as e:f.write(str(e).encode())
        rows.append({'name':name,'exit':code,'seconds':round(time.monotonic()-start,3),'log':log.name});save();print(name,code,flush=True)
        if code:raise RuntimeError(name+' failed; see '+str(log))
    def cmd(name,file,*args):step(name,[os.environ.get('ComSpec','cmd.exe'),'/d','/c',file,*args])
    py=sys.executable
    try:
        cmd('build','build.cmd')
        for name in ('settings','glsl','graph','hdr','multi','saver','static','performance','editor','locale'):
            cmd(name,'validate_'+name+'.cmd','--already-built')
        step('python-tests',[py,'-m','unittest','discover','-s','tools','-p','test_*.py'])
        for name in ('pacing','metrics','report','report_graph'):
            binary=val_dir/(name+'_test.exe')
            args=[binary] if name in ('pacing','metrics') else [binary,out/(name+'-synthetic')]
            step('run-'+name,args)
        step('check-report',[py,'tests/check_report.py',out/'report-synthetic'])
        step('check-graph-report',[py,'tools/check_graph_report.py',out/'report_graph-synthetic'])
        # Existing validators execute shader draws only into application-owned targets; corpus only creates pixel shaders.
        corpus=out/'corpus';step('corpus',[py,'tools/corpus_check.py','compatibility','--out',corpus,'--compile'])
        r=json.loads((corpus/'corpus.json').read_text(encoding='utf-8'));cases={x['path']:x for x in r['rows']}
        expected={'arrays.glsl','common.json','derivatives.glsl','graph.json','integer.glsl','math.glsl'}
        if set(cases)!=expected|{'unsupported-audio.json'} or any(cases[n]['status']!='compiled' for n in expected) or cases['unsupported-audio.json']['status']!='unsupported':raise RuntimeError('Fixture classification mismatch')
        step('corpus-warp-create',[val_dir/'corpus_probe.exe',*[corpus/b['file'] for n in sorted(expected) for b in cases[n]['bytecode']]])
        step('version',[bin_dir/'ShaderWall.exe','--version']);expected_version='ShaderWall '+rp.version(ROOT)
        if (out/'version.log').read_text().strip()!=expected_version:raise RuntimeError('Binary version mismatch')
        dist=out/'dist'
        for variant in ('runtime','import'):
            step('stage-'+variant,[py,build/'tools'/'stage.py','--variant',variant,'--build',bin_dir,'--out',dist])
        runtime_stage=dist/('ShaderWall-'+rp.version(ROOT)+'-win-x64')
        import_stage=dist/('ShaderWall-'+rp.version(ROOT)+'-win-x64-import')
        archive=out/(runtime_stage.name+'.zip');step('package',[py,build/'tools'/'release_pack.py','create','--stage',runtime_stage,'--out',archive])
        imports=out/(import_stage.name+'.zip');step('package-import-tools',[py,build/'tools'/'release_pack.py','create','--stage',import_stage,'--out',imports])
        step('verify-import-package',[py,build/'tools'/'release_pack.py','verify',imports])
        # Test the actual extracted distribution in a new working directory, not source tree.
        import zipfile
        rp.verify(archive);stage=out/'extracted';stage.mkdir()
        with zipfile.ZipFile(archive) as z:z.extractall(stage)
        package=stage/runtime_stage.name
        step('staged-version',[package/'ShaderWall.exe','--version'],cwd=out)
        step('staged-editor-self-test',[package/'ShaderWallSettings.exe','--self-test'],cwd=out)
        step('staged-list',[package/'ShaderWall.exe','--no-config','--list'],cwd=out)
        step('staged-multi-list',[package/'ShaderWall.exe','--multi','--no-config','--list'],cwd=out)
        step('staged-default-shader',[package/'ShaderWall.exe','--no-config','--print-settings'],cwd=out)
        settings=tomllib.loads((out/'staged-default-shader.log').read_text(encoding='utf-8'))
        # The staged catalogue decides which file the default resolves to, so a
        # changed bundled set does not need a gate edit.
        catalog=rp.read_catalog(package/rp.CATALOG)
        expected=(package/'shaders'/catalog['entries'][catalog['default']['hdr']]['file']).resolve()
        if Path(settings['shader']).resolve()!=expected:raise RuntimeError('Default shader does not resolve through the shipped catalogue')
        step('verify-package',[py,build/'tools'/'release_pack.py','verify',archive]);return 0
    except (OSError,RuntimeError,ValueError,KeyError) as e:print('Gate:',e,file=sys.stderr);save();return 1
if __name__=='__main__':sys.exit(main())
