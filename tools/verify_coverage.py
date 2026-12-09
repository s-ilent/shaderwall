"""Explicit native verification inventory and invocation evidence.

No test pass is inferred from building a binary. A successful child invocation
is evidence of execution, not proof that the child performed every assertion.
Extended checks and measurements have explicit reasons and no implied pass.
"""
from collections import Counter
from dataclasses import dataclass
from pathlib import Path
import re
import os

from verify_selection import D3D12_POLICY_TESTS, D3D12_EXACT_TESTS, GROUP_TARGETS, VALIDATOR_GROUPS
from verify_schedule import CPU_TESTS, python_jobs, PYTHON_STANDALONE, PYTHON_WRAPPERS

# These are actual command invocations, not the build prerequisite list. The
# second graph_abi invocation is the independent aggregate hardware timing case.
# Metadata's Python wrapper invokes its native executable too; both are kept.
VALIDATOR_CASES = {
    'settings': ('settings_test', 'defaults_config_test', 'library_seed_test', 'format_registry_test', 'console_unicode_test', 'recovery_win_test'),
    'glsl': ('shader_abi_test',),
    'graph': ('package_test', 'graph_abi_test', 'graph_inputs_policy_test', 'graph_inputs_abi_test', 'culture_abi_test'),
    'hdr': ('display_color_test', 'shader_parameters_test', 'shader_presets_test', 'package_metadata_test', 'package_metadata_test', 'cursor_policy_test', 'parameter_profile_test', 'hdr_portable_test', 'hdr_abi_test', 'hdr_swapchain_test', 'shader_output_test'),
    'multi': ('multi_test', 'resolution_test', 'multi_win_test'),
    'saver': ('saver_test', 'saver_win_test'),
    'static': ('static_test', 'static_reflection_test', 'static_policy_test', 'animation_clock_test', 'animation_metadata_test', 'animation_abi_test'),
    'performance': ('performance_test', 'visibility_test', 'visibility_win_test', 'performance_win_test', 'graph_abi_test'),
    'editor': ('editor_test', 'library_test', 'upgrade_fixture_test', 'parameter_migration_test', 'theme_test', 'gallery_test', 'diagnostic_test', 'editor_layout_test', 'ui_layout_test', 'ui_imgui_test', 'ui_portable_test', 'defaults_config_test'),
    'locale': ('locale_label_test', 'locale_test', 'language_model_test', 'native_strings_test', 'locale_catalog_check', 'locale_catalog_check'),
}
# Built, but deliberately not part of a normal functional gate. Keep these
# explicit; a new exemption requires review, a reason and a runnable entry point.
EXTENDED = {
    'aurora_parity_test': ('extended', 'validate_aurora.cmd --already-built', '212-case numeric sweep; authoring comparison additionally needs the original page'),
    'aurora_star_size_test': ('extended', 'validate_aurora.cmd --already-built', 'high-resolution Aurora sizing checks'),
    'aurora_banding_test': ('measurement', 'validate_aurora.cmd --already-built', 'reports banding; no numeric visibility acceptance threshold'),
    'aurora_benchmark_test': ('measurement', 'build/validation/aurora_benchmark_test.exe shaders', 'hardware 4K performance measurement'),
    'd3d12_foundation_test': ('extended', 'build/validation/d3d12_foundation_test.exe --debug', 'explicit hardware/composition/debug preconditions and skip modes'),
    'graph_source_test': ('extended', 'build/validation/graph_source_test.exe shaders/culture.swg [more .swg paths]', 'uncached graph compile-only diagnostic; production graph draws covered by shader probes'),
    'catalogue_render_test': ('extended', 'build/validation/catalogue_render_test.exe build/bin', 'legacy hardware FP16 diagnostic; known RGB-stride and native LUT/binding limitations; not a qualification substitute'),
}
# Not a standalone regression: saver_win_test owns this child process.
SUPPORT = {'saver-test.scr': ('src/saver.cpp', 'saver_win_test', 'isolated screensaver integration fixture')}
EXPERIMENT = {'abi_session_test': ('tests/abi_session_test.cpp', 'validate_abi_session.cmd --shared', 'opt-in shared WARP session; standalone exact cases remain mandatory')}
SOURCE_ONLY = {'tests/gpu_microbench.cpp': ('measurement', 'manual hardware GPU microbenchmark; not a normal Zig validation target')}
# Each direct step must execute the exact binary, not simply have the right name.
DIRECT = {
    'dxc': {'dxc-policy': 'dxc_policy_test', 'dxc-runtime': 'dxc_runtime_test', 'd3d12-dxil-render': 'd3d12_probe', **{'d3d12-exact-'+n: n for n in D3D12_EXACT_TESTS}},
    'shader': {'shader-d3d11': 'shader_verify_d3d11', 'shader-d3d12': 'shader_verify_d3d12'},
    'reports': {'run-'+n: n+'_test' for n in ('pacing','metrics','report','report_graph','benchmark_identity')},
    'corpus': {'corpus-warp-create': 'corpus_probe'},
    'catalogue': {'colour-contract': 'colour_contract_test'},
}
# The benchmark identity test gets a private, not-yet-created directory and
# therefore isn't moved to the no-argument CPU pool.
MARKER = 'SW_VERIFY_EXECUTED '
COMMAND = re.compile(r'^\s*(?:build\\validation\\(?P<direct>[\w-]+)\.exe\b|"%SHADERWALL_PYTHON%" tools\\(?:test_shader_output|test_shader_metadata)\.py\b[^\n]*?build\\validation\\(?P<wrapped>[\w-]+)\.exe\b).*?\|\| exit /b 1\s*$', re.I)


@dataclass(frozen=True)
class Case:
    group: str
    binary: str
    step: str
    marker: str = ''
    conditional: str = ''

    @property
    def id(self):
        return self.marker or self.step


def case_list(groups, product_locales=True):
    groups = set(groups)
    cases = []
    for group in VALIDATOR_GROUPS:
        if group not in groups:
            continue
        count = Counter()
        for name in VALIDATOR_CASES[group]:
            count[name] += 1
            # CPU-owned commands are executed in the worker pool; their batch
            # command is suppressed, so only the direct row is required.
            if name in CPU_TESTS.get(group, ()):
                continue
            marker = f'{group}:{name}:{count[name]}'
            conditional = 'product-locales' if marker == 'locale:locale_catalog_check:2' else ''
            if conditional and not product_locales:
                continue
            cases.append(Case(group, name, group, marker, conditional))
    for group in sorted(groups):
        for name in CPU_TESTS.get(group, ()):
            cases.append(Case(group, name, 'cpu-'+name))
        for step, name in DIRECT.get(group, {}).items():
            cases.append(Case(group, name, step))
    if 'smoke' in groups:
        cases.append(Case('smoke', 'settings_test', 'smoke-settings'))
    if len({c.id for c in cases}) != len(cases):
        raise ValueError('Duplicate verification case IDs')
    return cases


FULL_GROUPS = (*VALIDATOR_GROUPS, 'shader', 'dxc', 'reports', 'corpus', 'catalogue', 'policy-extra')


def required_binaries():
    return {c.binary for c in case_list(FULL_GROUPS)}


def source_for(name):
    return 'tests/shader_verify_test.cpp' if name in ('shader_verify_d3d11','shader_verify_d3d12') else f'tests/{name}.cpp'


def source_inventory():
    return {source_for(n) for n in required_binaries() | EXTENDED.keys()} | {x[0] for x in EXPERIMENT.values()} | set(SOURCE_ONLY)


def audit_sources(root):
    root = Path(root)
    actual = {p.relative_to(root).as_posix() for p in (root/'tests').rglob('*') if p.is_file() and p.suffix.lower() in ('.cpp','.cxx','.cc','.c')}
    expected = source_inventory()
    errors = [f'Unregistered test source: {p}' for p in sorted(actual-expected)]
    errors += [f'Registered test source missing: {p}' for p in sorted(expected-actual)]
    for name in sorted(PYTHON_STANDALONE | PYTHON_WRAPPERS):
        if not (root/'tools'/name).is_file():errors.append(f'Registered Python script missing: tools/{name}')
    for c in case_list(FULL_GROUPS):
        if c.binary not in GROUP_TARGETS.get(c.group, ()):
            errors.append(f'Case {c.id} missing build target {c.binary} in {c.group}')
    return errors


def audit_outputs(val_dir, shared_abi=False):
    expected = {n+'.exe' for n in required_binaries() | EXTENDED.keys()} | set(SUPPORT)
    if shared_abi:
        expected |= {n+'.exe' for n in EXPERIMENT}
    actual = {p.name for p in Path(val_dir).iterdir() if p.is_file() and p.suffix.lower() in ('.exe','.scr')}
    return ([f'Unregistered built validation binary: {n}' for n in sorted(actual-expected)] +
            [f'Registered validation binary missing: {n}' for n in sorted(expected-actual)])


def annotate_validator(text, group):
    """Add only post-success markers; preserve existing conditional blocks.

    Checked against the original invocation list at installation. Changes to
    commands must update registration. This is deliberately not a general CMD
    interpreter. Unsupported native test command shapes fail closed.
    """
    actual = []
    counts = Counter()
    lines = []
    for line in text.splitlines(keepends=True):
        lines.append(line)
        match = COMMAND.fullmatch(line.rstrip('\n'))
        if not match:
            if re.search(r'build\\validation\\[\w-]+\.exe\b', line, re.I) and not line.lstrip().lower().startswith('rem '):
                raise ValueError(f'{group}: unrecognised validation executable invocation: {line.strip()}')
            continue
        name = match.group('direct') or match.group('wrapped')
        actual.append(name)
        counts[name] += 1
        indent = line[:len(line)-len(line.lstrip())]
        lines.append(f'{indent}echo {MARKER}{group}:{name}:{counts[name]}\n')
    if tuple(actual) != VALIDATOR_CASES[group]:
        raise ValueError(f'{group}: validator invocation roster changed: {actual!r}')
    return ''.join(lines)


def filename(arg):
    # Windows paths also parse correctly on a portable test host.
    return str(arg).replace('\\','/').rsplit('/',1)[-1].lower()


def audit_execution(root, out, rows, groups):
    """Evidence from the fresh current-run gate rows and successful logs."""
    root, out = Path(root), Path(out)
    cases = case_list(groups, (root/'locales').is_dir())
    by_step = {}
    errors = []
    for row in rows:
        name = row.get('name')
        if name in by_step:
            errors.append(f'Duplicate gate step: {name}')
        by_step[name] = row
    expected_markers = {c.marker for c in cases if c.marker}
    seen_markers = Counter()
    for group in set(groups) & set(VALIDATOR_GROUPS):
        row = by_step.get(group, {})
        if row.get('exit') != 0:
            errors.append(f'Validator missing or failed: {group}')
            continue
        if f'validate_{group}.cmd' not in [filename(a) for a in row.get('argv', ())]:
            errors.append(f'Wrong validator invocation: {group}')
            continue
        try:
            # Require the current step's conventional log path, not a stale
            # or caller-selected external log. The gate output is newly made.
            if row.get('log') != group+'.log':
                raise ValueError('unexpected log path')
            lines = (out/row['log']).read_text(encoding='utf-8', errors='replace').splitlines()
        except (OSError, ValueError) as exc:
            errors.append(f'Missing validator evidence {group}: {exc}')
            continue
        for line in lines:
            if line.startswith(MARKER):
                marker = line[len(MARKER):].strip()
                if marker not in expected_markers or not marker.startswith(group+':'):
                    errors.append(f'Unexpected execution marker: {marker}')
                seen_markers[marker] += 1
    results = []
    for c in cases:
        row = by_step.get(c.step, {})
        if c.marker:
            ok = seen_markers[c.marker] == 1
        else:
            argv = row.get('argv', ())
            expected_path = root/'build'/'validation'/(c.binary+'.exe')
            ok = (row.get('exit') == 0 and bool(argv) and
                  os.path.normcase(str(Path(argv[0]).resolve())) == os.path.normcase(str(expected_path.resolve())) and
                  row.get('log') == c.step+'.log' and (out/row['log']).is_file())
        if not ok:
            errors.append(f'Execution evidence missing, failed or duplicated: {c.id}')
        results.append({'case':c.id,'group':c.group,'binary':c.binary,'step':c.step,'status':'executed-exit-zero' if ok else 'missing-or-failed'})
    return {'schema':1,'groups':list(groups),'cases':results,'errors':errors,
            'excluded':[{'binary':n,'scope':scope,'command':cmd,'reason':reason,'status':'not-qualified-by-this-gate'} for n,(scope,cmd,reason) in EXTENDED.items()],
            'support':SUPPORT,'experiments':EXPERIMENT,'source_only':SOURCE_ONLY}


def audit_python(root, out, rows, python):
    jobs = python_jobs(root, python)
    by_name = {r.get('name'): r for r in rows}
    errors, results = [], []
    for job in jobs:
        row = by_name.get(job.name, {})
        result = {'case':job.name,'status':'missing-or-failed'}
        if row.get('exit') != 0 or tuple(row.get('argv', ())) != job.argv or row.get('log') != job.name+'.log':
            errors.append('Missing or wrong Python invocation: '+job.name)
        else:
            try:
                log = (Path(out)/row['log']).read_text(encoding='utf-8', errors='replace')
                if job.name == 'python-test_gt7':
                    match = re.search(r'^PASS: (\d+) neutral/colour cases;',log,re.M)
                    if not match or int(match[1]) < 1:raise ValueError('missing numeric-test result')
                    result.update(status='executed-exit-zero',numeric_cases=int(match[1]))
                else:
                    matches = re.findall(r'^Ran (\d+) tests? in [^\r\n]+$',log,re.M)
                    if len(matches)!=1 or int(matches[0])<1:raise ValueError('unittest executed zero tests or missing/ambiguous summary')
                    # Do not equate an exit-zero run with zero skipped cases.
                    summaries = re.findall(r'^OK(?: \(([^\r\n]*)\))?$', log, re.M)
                    if len(summaries)!=1:raise ValueError('missing/ambiguous unittest result')
                    skipped = re.search(r'(?:^|, )skipped=(\d+)(?:,|$)', summaries[0])
                    result.update(status='executed-exit-zero',tests=int(matches[0]),skipped=int(skipped[1]) if skipped else 0,summary=summaries[0])
            except (OSError,ValueError) as exc:
                errors.append(f'{job.name}: {exc}')
        results.append(result)
    return {'cases':results,'errors':errors}


def audit_validator_sources(root):
    """Check source markers still sit immediately after their owned command."""
    errors=[]
    for group in VALIDATOR_GROUPS:
        try:
            path=Path(root)/f'validate_{group}.cmd'
            text=path.read_text(encoding='utf-8')
            stripped=''.join(line for line in text.splitlines(keepends=True)
                             if not line.lstrip().startswith('echo '+MARKER))
            if annotate_validator(stripped,group)!=text:
                raise ValueError('execution markers are missing, changed, or detached from the actual commands')
        except (OSError,ValueError) as exc:errors.append(f'Validator {group}: {exc}')
    return errors


if __name__=='__main__':
    import argparse,json,sys
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--root',type=Path,default=Path.cwd())
    args=p.parse_args();errors=audit_sources(args.root)+audit_validator_sources(args.root)
    print(json.dumps({'native_sources':len(source_inventory()),'default_validation_binaries':len(required_binaries()|EXTENDED.keys())+len(SUPPORT),
                      'required_cases':len(case_list(FULL_GROUPS)),'errors':errors},indent=2))
    sys.exit(int(bool(errors)))
