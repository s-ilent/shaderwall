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
import fetch_dxc
from verify_workspace import atomic_json, workspace_for, workspace_lock
from verify_selection import GROUP_TARGETS, VALIDATOR_GROUPS, ordered_groups, targets_for, resolve_shader, catalogue
from verify_schedule import native_jobs, python_jobs, run_jobs
from verify_selection import D3D12_EXACT_TESTS
from verify_coverage import FULL_GROUPS, audit_sources, audit_outputs, audit_execution, audit_python, audit_validator_sources
from verify_source_mirror import Mirror, reset_tree, stamp_copied_input
from verify_build_impact import inventory, observation, read_baseline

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
    p.add_argument('--workspace',type=Path,default=workspace_for(ROOT),help='worktree-scoped persistent build caches; explicit overrides are locked')
    p.add_argument('--scope',choices=('quick','functional','release'),default='release')
    p.add_argument('--group',action='append',choices=tuple(GROUP_TARGETS),default=[])
    p.add_argument('--shader',action='append',default=[],help='native shader path or bundled ID')
    p.add_argument('--cold',action='store_true',help='ignore the compiler cache and build from scratch')
    a=p.parse_args()
    if a.scope=='quick' and not a.group:p.error('Quick gate requires at least one selected group')
    if a.scope!='quick' and a.group:p.error('Explicit groups are only valid for quick scope')
    if a.scope=='quick' and a.shader and 'shader' not in a.group:p.error('Shader selection requires shader group')
    if os.name!='nt':p.error('Windows SDK/runtime required')
    if sys.version_info<(3,11):p.error('Python 3.11+ required for full release gate (Strata TOML audit)')
    out=a.out.resolve()
    workspace=a.workspace.resolve()
    if out.exists():p.error('Output must be a new directory')
    if out==ROOT or ROOT in out.parents:p.error('Output must be outside the source tree')
    if workspace==ROOT or ROOT in workspace.parents:p.error('Workspace must be outside the source tree')
    if workspace==out or workspace in out.parents or out in workspace.parents:
        p.error('Output and workspace must be disjoint')
    try:
        with workspace_lock(workspace):
            return execute(a,p,out,workspace)
    except (OSError, RuntimeError, ValueError) as e:
        p.error(str(e))


def execute(a,p,out,workspace):
    started=time.perf_counter()
    full=a.scope!='quick'
    groups=ordered_groups(a.group) if not full else ()
    def selected(group):return full or group in groups
    targets=() if full else targets_for(groups)
    dependency=ROOT/'third_party'/'imgui'
    try:imgui.verify(dependency)
    except (OSError,ValueError) as e:p.error('Settings editor dependency required: python tools/imgui_dependency.py fetch ('+str(e)+')')
    dxc=ROOT/'third_party'/'dxc'
    try:fetch_dxc.verify(dxc)
    except (OSError,ValueError,KeyError,TypeError) as e:p.error('DXC unavailable or invalid: python tools/fetch_dxc.py --verify ('+str(e)+')')
    out.mkdir(parents=True);rows=[];build=workspace/'source';manifest={};complete=False
    bin_dir=build/'build'/'bin';val_dir=build/'build'/'validation'
    # Experimental: preserve only content-identical source inputs. The
    # existing clean-copy path remains the default until native timings prove
    # a net benefit from stable file identity. Both remove generated outputs.
    use_mirror=not a.cold and os.environ.get('SHADERWALL_INCREMENTAL_MIRROR')=='1'
    if not use_mirror:reset_tree(build)
    mirror=Mirror(ROOT,build) if use_mirror else None
    manifest=mirror.manifest if mirror is not None else {}
    stamps_path=workspace/'source-stamps.json'
    old_stamps=read_baseline(stamps_path) if not a.cold else None
    if not isinstance(old_stamps,dict):old_stamps={}
    stamps={}
    mirror_stats={'copied':0,'reused':0,'removed':0,'bytes_written':0,'bytes_reused':0}
    def stage_input(src,rel=None):
        rel=src.relative_to(ROOT) if rel is None else rel
        if mirror is not None:mirror.add(src,rel);return
        dest=build/rel;dest.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(src,dest)
        key=rel.as_posix();manifest[key]=hashlib.sha256(dest.read_bytes()).hexdigest()
        stamps[key]=stamp_copied_input(dest,manifest[key],old_stamps.get(key))
        mirror_stats['copied']+=1;mirror_stats['bytes_written']+=dest.stat().st_size
    # Allowlisted source files; no old .exe/.obj/report/config artifacts are ever
    # copied. copy2 keeps mtimes so a content-keyed compiler cache still hits.
    # Avoid traversing .git, old builds and generated staging trees at all.
    source_roots=('tools','fixtures','shaders','compatibility','src','tests','docs','locales')
    candidates=list(ROOT.iterdir())
    for directory in source_roots:
        candidates.extend((ROOT/directory).rglob('*'))
    for src in sorted(candidates):
        rel=src.relative_to(ROOT)
        if src.is_symlink() or not src.is_file() or any(s in ('__pycache__','.git','validation') for s in rel.parts):continue
        if len(rel.parts)==1 and (src.suffix in ('.h','.cpp','.rc','.cmd','.md','.py','.txt','.zig') or rel.name=='LICENSE') or len(rel.parts)>1 and rel.parts[0] in ('tools','fixtures','shaders','compatibility','src','tests','docs','locales') and src.suffix in ('.py','.json','.glsl','.hlsl','.swg','.png','.ico','.bin','.fixture','.h','.hpp','.inl','.inc','.cpp','.rc','.md','.toml','.txt','.po','.mo','.pot'):
            stage_input(src,rel)
    for name in (*imgui.FILES,'manifest.json'):
        stage_input(dependency/name)
    compiler = Path('third_party/d3dcompiler/d3dcompiler_47.dll')
    stage_input(ROOT / compiler)
    rel = Path('third_party/tomlplusplus/toml.hpp')
    src = ROOT / rel
    stage_input(src,rel)
    # Vendored gettext runtime. Copied explicitly because third_party is outside
    # the allowlisted product source roots, and hashed so the gate records exactly
    # which pinned sources it compiled.
    for extra in sorted((ROOT/'third_party'/'dp_intl').rglob('*')):
        if not extra.is_file():continue
        rel = extra.relative_to(ROOT)
        stage_input(extra,rel)
    # The pin is verified before copying and again in the isolated tree. Only
    # manifest members are admitted, not arbitrary files in the local SDK.
    dxc_manifest=json.loads((dxc/'manifest.json').read_text(encoding='utf-8'))
    for name in sorted(set(dxc_manifest['files'])|{'manifest.json'}):
        stage_input(dxc/name)
    if mirror is not None:
        mirror_stats=mirror.finish()
        stamps={key:{'sha256':value,'mtime_ns':(build/key).stat().st_mtime_ns} for key,value in manifest.items()}
    atomic_json(stamps_path,stamps)
    fetch_dxc.verify(build/'third_party'/'dxc')
    atomic_json(out/'source-hashes.json',manifest)
    rows.append({'name':'snapshot','exit':0,'seconds':time.perf_counter()-started,'mode':'incremental-mirror' if use_mirror else 'clean-copy',**mirror_stats})
    env=os.environ.copy();env['SHADERWALL_PYTHON']=sys.executable
    env.update(tool_paths())
    # Record the stable caller/compiler environment before replacing per-run
    # scratch/config paths. Never include the random output directory in the
    # bytecode key. Hashing the actual native probe and loaded compiler DLLs
    # is performed inside each native probe, not inferred from a manifest.
    for key in ('SHADERWALL_VERIFY_NATIVE_CACHE','SHADERWALL_VERIFY_COMPILER_CONTEXT',
                'SHADERWALL_VERIFY_IMPORT_CACHE_MODE'):
        env.pop(key,None)
    compiler_context=hashlib.sha256(json.dumps([sorted(env.items()),platform.platform(),sys.version],
                                               separators=(',',':')).encode()).hexdigest()
    env['SHADERWALL_VERIFY_COMPILER_CONTEXT']=compiler_context
    env['SHADERWALL_VERIFY_IMPORT_CACHE_MODE']='cold' if a.cold else 'run-local'
    if not a.cold:env['SHADERWALL_VERIFY_NATIVE_CACHE']=str(workspace/'shader-cache-v1')
    # Always test the compiler frontend built by this very invocation.
    env['SHADERWALL_COMPILE']=str(bin_dir/'ShaderWallCompile.exe')
    env['LOCALAPPDATA']=str(out/'isolated-localappdata');Path(env['LOCALAPPDATA']).mkdir()
    scratch=out/'scratch';scratch.mkdir()
    env['TEMP']=env['TMP']=env['TMPDIR']=str(scratch)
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
        atomic_json(out/'gate.json',{'schema':2,'scope':a.scope,'groups':list(groups),'targets':list(targets),'candidate':rp.version(build),
                    'os':platform.platform(),'python':sys.version,
                    'seconds':time.perf_counter()-started,
                    'cache':{'workspace':str(workspace),'reused':reused,'cold':a.cold,
                             'native_shader_cache':not a.cold,'import_shader_cache':'disabled' if a.cold else 'run-local'},'steps':rows,
                    'status':'offscreen-pass-only' if complete and all(x['exit']==0 for x in rows) else 'incomplete-or-failed'})
    def step(name,args,timeout=900,cwd=build):
        start=time.monotonic();log=out/(name+'.log');code=-1
        with log.open('wb') as f:
            try:code=subprocess.run(list(map(str,args)),cwd=cwd,env=env,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
            except (OSError,subprocess.TimeoutExpired) as e:f.write(str(e).encode())
        rows.append({'name':name,'exit':code,'seconds':round(time.monotonic()-start,3),'log':log.name,'argv':list(map(str,args))});save();print(name,code,flush=True)
        if code:raise RuntimeError(name+' failed; see '+str(log))
    def cpu_batch(jobs):
        start=time.perf_counter()
        batch=run_jobs(jobs,build,env,out)
        rows.extend(batch)
        rows.append({'name':'cpu-batch-'+(batch[0]['name'] if batch else 'empty'),
                     'exit':1 if any(x['exit'] for x in batch) else 0,
                     'seconds':time.perf_counter()-start})
        save()
        for item in batch:print(item['name'],item['exit'],flush=True)
        if any(x['exit'] for x in batch):raise RuntimeError('CPU verification failed; see individual logs in '+str(out))
    def cmd(name,file,*args):step(name,[os.environ.get('ComSpec','cmd.exe'),'/d','/c',file,*args])
    py=sys.executable
    try:
        coverage_groups=FULL_GROUPS if full else groups
        errors=audit_sources(ROOT)+audit_sources(build)+audit_validator_sources(build)
        if errors:
            atomic_json(out/'coverage.json',{'schema':1,'status':'inventory-failed','errors':errors})
            raise RuntimeError('Verification source inventory: '+ '; '.join(errors))
        cmd('build','build.cmd','--build-only',*targets)
        if full:
            errors=audit_outputs(val_dir,env.get('SHADERWALL_SHARED_ABI_SESSION')=='1')
            if errors:
                atomic_json(out/'coverage.json',{'schema':1,'status':'inventory-failed','errors':errors})
                raise RuntimeError('Verification binary inventory: '+ '; '.join(errors))
        # Shadow mode: compare real linked artifacts only after complete builds.
        # Never use this report to omit a validator until native equivalence
        # testing and source/fixture dependency audits are complete.
        impact_state=None
        impact_baseline=workspace/'full-build-impact.json'
        if full and env.get('SHADERWALL_BUILD_IMPACT')=='1':
            impact_state={'schema':1,'context':compiler_context,'inputs':manifest,'outputs':inventory(build)}
            atomic_json(out/'build-impact.json',observation(read_baseline(impact_baseline),impact_state,GROUP_TARGETS))
        # Build once, then CPU-only work. Complete this phase before starting
        # any GPU, desktop, fixture-producing or timing-sensitive validators.
        cpu_groups=coverage_groups
        jobs=native_jobs(val_dir,cpu_groups)
        python_suite=python_jobs(build,py) if selected('python') else []
        jobs.extend(job for job in python_suite if job.parallel)
        if jobs:cpu_batch(jobs)
        if selected('dxc'):
            # A genuine D3D12 draw with signed DXIL (not merely a device/compile
            # check). Preserve the runtime regression's cold/warm/corruption cases.
            step('dxc-provision-tests',[py,'tests/dxc_provision_test.py'])
            step('dxc-policy',[val_dir/'dxc_policy_test.exe'])
            step('dxc-runtime',[val_dir/'dxc_runtime_test.exe','--emit',out/'runtime-dxc'])
            step('d3d12-dxil-render',[val_dir/'d3d12_probe.exe','--vs',out/'runtime-dxc.vs.dxil','--ps',out/'runtime-dxc.ps.dxil'])
        if selected('dxc'):
            for name in D3D12_EXACT_TESTS:
                step('d3d12-exact-'+name,[val_dir/(name+'.exe')])
        if selected('shader'):
            # Explicit full/release verification really covers all bundled
            # native wallpapers on both backends, including on a new checkout.
            entries,_=catalogue(build) if full else ([],{})
            requested=sorted(set(a.shader)|{'bundled:'+row['id'] for row in entries})
            shaders=[build/resolve_shader(build, item) for item in requested]
            shader_args=list(dict.fromkeys(shaders)) or ['--fixture-only']
            for backend in ('d3d11','d3d12'):
                step('shader-'+backend,[val_dir/('shader_verify_'+backend+'.exe'),*shader_args])
        for name in VALIDATOR_GROUPS:
            if selected(name):cmd(name,'validate_'+name+'.cmd','--already-built',
                                  '--discovery-owned' if selected('python') else '--no-discovery','--cpu-owned')
        # Unknown and native-integration Python modules run after the legacy
        # fixture-producing validators, preserving the original gate order.
        serial_python=[job for job in python_suite if not job.parallel]
        if serial_python:cpu_batch(serial_python)
        if selected('reports'):
            for name in ('pacing','metrics','report','report_graph'):
                binary=val_dir/(name+'_test.exe')
                args=[binary] if name in ('pacing','metrics') else [binary,out/(name+'-synthetic')]
                step('run-'+name,args)
            step('check-report',[py,'tests/check_report.py',out/'report-synthetic'])
            step('check-graph-report',[py,'tools/check_graph_report.py',out/'report_graph-synthetic'])
        if selected('reports'):
            step('run-benchmark_identity',[val_dir/'benchmark_identity_test.exe',out/'benchmark-identity-scratch'])
        if selected('catalogue'):
            step('colour-contract',[val_dir/'colour_contract_test.exe',bin_dir])
        if selected('corpus'):
            # Existing validators execute shader draws only into application-owned targets; corpus only creates pixel shaders.
            corpus=out/'corpus';step('corpus',[py,'tools/corpus_check.py','compatibility','--out',corpus,'--compile'])
            r=json.loads((corpus/'corpus.json').read_text(encoding='utf-8'));cases={x['path']:x for x in r['rows']}
            expected={'arrays.glsl','common.json','derivatives.glsl','graph.json','integer.glsl','math.glsl'}
            if set(cases)!=expected|{'unsupported-audio.json'} or any(cases[n]['status']!='compiled' for n in expected) or cases['unsupported-audio.json']['status']!='unsupported':raise RuntimeError('Fixture classification mismatch')
            step('corpus-warp-create',[val_dir/'corpus_probe.exe',*[corpus/b['file'] for n in sorted(expected) for b in cases[n]['bytecode']]])
        if selected('version'):
            step('version',[bin_dir/'ShaderWall.exe','--version']);expected_version='ShaderWall '+rp.version(ROOT)
            if (out/'version.log').read_text().strip()!=expected_version:raise RuntimeError('Binary version mismatch')
        if 'smoke' in groups:step('smoke-settings',[val_dir/'settings_test.exe'])
        # Completion requires fresh execution evidence, not merely a built target
        # or a successful parent validator. Exclusions are explicit and reported.
        coverage=audit_execution(build,out,rows,coverage_groups)
        if selected('python'):
            py_coverage=audit_python(build,out,rows,py)
            coverage['python']=py_coverage['cases'];coverage['errors'].extend(py_coverage['errors'])
        coverage['status']='execution-incomplete' if coverage['errors'] else 'execution-accounted-for'
        atomic_json(out/'coverage.json',coverage)
        if coverage['errors']:raise RuntimeError('Verification execution coverage: '+ '; '.join(coverage['errors']))
        if a.scope!='release':
            if impact_state is not None:atomic_json(impact_baseline,impact_state)
            complete=True;save();return 0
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
        step('verify-package',[py,build/'tools'/'release_pack.py','verify',archive])
        # Do not qualify a release that silently drops the backend. Compare
        # the actual extracted payloads to the validated build.
        for filename in ('dxcompiler.dll','dxil.dll','dxc-manifest.json','DXC-NOTICES.txt'):
            if not (package/filename).is_file() or (package/filename).read_bytes()!=(bin_dir/filename).read_bytes():
                raise RuntimeError('DXC distribution is incomplete: '+filename)
        step('staged-backend-check',[package/'ShaderWall.exe','--backend-check'],cwd=out)
        if impact_state is not None:atomic_json(impact_baseline,impact_state)
        complete=True;save();return 0
    except (OSError,RuntimeError,ValueError,KeyError) as e:
        print('Gate:',e,file=sys.stderr)
        if not (out/'coverage.json').exists():
            # An earlier failure cannot be called a completed coverage run.
            atomic_json(out/'coverage.json',{'schema':1,'status':'aborted-before-coverage','errors':[str(e)]})
        save();return 1
if __name__=='__main__':sys.exit(main())
