"""Conservative functional scope planning; no runtime result is cached.

A successful functional snapshot is a *selection baseline*, not a replacement
for execution. Missing mappings, changed infrastructure, shared source/header
edits, additions/removals/renames and changed tool context expand to full.
"""
from dataclasses import dataclass
import os
from pathlib import Path, PurePosixPath
import platform
import shutil
import subprocess
import sys
import tomllib

from verify_dependencies import digest, file_digest

# Existing DXC test cohort: policy-only checks may run in the CPU lane;
# exact offscreen D3D12 tests retain separate process/device ownership.
D3D12_POLICY_TESTS = (
    'd3d12_batch_policy_test', 'd3d12_editor_policy_test', 'd3d12_frame_leases_test',
    'd3d12_graph_layout_test', 'd3d12_graph_replay_policy_test', 'd3d12_native_layout_test',
    'd3d12_preview_policy_test', 'd3d12_replay_policy_test', 'd3d12_root11_policy_test',
    'd3d12_shared_policy_test', 'd3d12_specialized_root_policy_test',
)
D3D12_EXACT_TESTS = (
    'd3d12_graph_test', 'd3d12_lut_test', 'd3d12_preview_test', 'd3d12_replay_test',
    'd3d12_root11_test', 'd3d12_specialized_root_test',
)
# Foundation reports intentional SKIPs (debug/composition/hardware modes).
# Do not count those as ordinary full-gate passes; explicit qualification only.
D3D12_EXTENDED_TESTS = ('d3d12_foundation_test',)

# Coarse groups are the existing validator scripts, with their executable
# prerequisites enumerated explicitly. Do not infer dependencies from the
# presence of an old build artifact. `performance` requires the graph fixture.
GROUP_TARGETS = {
    'settings': ('settings_test', 'defaults_config_test', 'library_seed_test', 'format_registry_test',
                 'ShaderWall', 'console_unicode_test', 'recovery_win_test'),
    'glsl': ('ShaderWallCompile', 'shader_abi_test'),
    'graph': ('ShaderWallCompile', 'package_test', 'graph_abi_test', 'graph_inputs_policy_test',
              'graph_inputs_abi_test', 'culture_abi_test'),
    'hdr': ('ShaderWallCompile', 'display_color_test', 'shader_parameters_test', 'shader_presets_test',
            'package_metadata_test', 'cursor_policy_test', 'parameter_profile_test', 'hdr_portable_test',
            'hdr_abi_test', 'hdr_swapchain_test', 'shader_output_test'),
    'multi': ('ShaderWall', 'multi_test', 'resolution_test', 'multi_win_test'),
    'saver': ('ShaderWall', 'ShaderWallSettings', 'ShaderWallSaver', 'saver_test', 'saver_win_test', 'saver-integration'),
    'static': ('ShaderWallCompile', 'static_test', 'static_reflection_test', 'static_policy_test',
               'animation_clock_test', 'animation_metadata_test', 'animation_abi_test'),
    'performance': ('performance_test', 'visibility_test', 'visibility_win_test', 'performance_win_test', 'graph_abi_test'),
    'editor': ('ShaderWall', 'ShaderWallSettings', 'ShaderWallCompile', 'editor_test', 'library_test',
               'upgrade_fixture_test', 'parameter_migration_test', 'theme_test', 'gallery_test', 'diagnostic_test',
               'editor_layout_test', 'ui_layout_test', 'ui_imgui_test', 'ui_portable_test', 'defaults_config_test'),
    'locale': ('locale_label_test', 'locale_test', 'language_model_test', 'native_strings_test', 'locale_catalog_check'),
    'dxc': ('dxc_policy_test', 'dxc_runtime_test', 'd3d12_probe', *D3D12_POLICY_TESTS, *D3D12_EXACT_TESTS),
    'reports': ('pacing_test', 'metrics_test', 'report_test', 'report_graph_test', 'benchmark_identity_test'),
    'policy-extra': ('batch_replay_mock_test', 'deployment_names_test', 'shader_container_test'),
    'catalogue': ('colour_contract_test',),
    'corpus': ('ShaderWallCompile', 'corpus_probe'),
    'version': ('ShaderWall',),
    'shader': ('shader_verify_d3d11', 'shader_verify_d3d12', 'shader_cache_test', 'readback_batch_test'),
    'python': ('ShaderWall', 'ShaderWallCompile'),
    'smoke': ('settings_test',),
}
VALIDATOR_GROUPS = ('settings', 'glsl', 'graph', 'hdr', 'multi', 'saver', 'static', 'performance', 'editor', 'locale')
# Dependency ordering and deterministic target ordering are separate concerns.
GROUP_ORDER = ('dxc', 'shader', 'python', *VALIDATOR_GROUPS, 'reports', 'corpus', 'catalogue', 'policy-extra', 'version', 'smoke')
NATIVE_SUFFIXES = {'.hlsl', '.swg'}


@dataclass(frozen=True)
class Plan:
    full: bool
    groups: tuple = ()
    shaders: tuple = ()
    reason: str = ''

    @property
    def targets(self):
        return targets_for(self.groups)


def targets_for(groups):
    names = set(groups)
    if names - GROUP_TARGETS.keys():
        raise ValueError('Unknown verification group: ' + ', '.join(sorted(names - GROUP_TARGETS.keys())))
    if 'performance' in names:
        names.add('graph')
    return tuple(sorted({'assets', *(t for g in names for t in GROUP_TARGETS[g])}))


def ordered_groups(groups):
    names = set(groups)
    if names - GROUP_TARGETS.keys():
        raise ValueError('Unknown verification group')
    if 'performance' in names:
        names.add('graph')
    return tuple(g for g in GROUP_ORDER if g in names)


def catalogue(root):
    shader_dir = Path(root) / 'shaders'
    data = tomllib.loads((shader_dir / 'defaults.toml').read_text(encoding='utf-8'))
    entries = data['bundled']
    if not isinstance(entries, list):
        raise ValueError('Invalid bundled catalogue')
    return entries, data['default']


def resolve_shader(root, name):
    """Return a source-tree-relative native shader path, never an arbitrary path."""
    root = Path(root).resolve()
    entries, _ = catalogue(root)
    candidates = set()
    key = name.removeprefix('bundled:')
    for row in entries:
        payload = row['file']
        if not isinstance(payload, str) or not isinstance(row['id'], str):
            raise ValueError('Invalid bundled entry')
        if PurePosixPath(payload).name != payload or '\\' in payload or ':' in payload:
            raise ValueError('Unsafe shader catalogue path: ' + payload)
        if row['id'] == key:
            candidates.add(payload)
        elif not name.startswith('bundled:') and (payload == key or Path(payload).stem == key or row.get('title') == key):
            candidates.add(payload)
    if not name.startswith('bundled:'):
        direct = key.removeprefix('shaders/')
        if direct and PurePosixPath(direct).name == direct and '\\' not in direct and ':' not in direct:
            if (root / 'shaders' / direct).is_file():
                candidates.add(direct)
    if len(candidates) != 1:
        raise ValueError(f'Shader {name!r} is missing or ambiguous; use bundled:ID or a native filename')
    filename = candidates.pop()
    path = root / 'shaders' / filename
    if path.suffix.lower() not in NATIVE_SUFFIXES:
        raise ValueError(f'{name!r}: targeted FXC/DXC rendering currently supports native .hlsl/.swg only')
    if path.is_symlink() or not path.is_file() or path.resolve().parent != (root / 'shaders').resolve():
        raise ValueError('Shader payload missing or outside the shader tree: ' + filename)
    return 'shaders/' + filename


def snapshot(root, environment=None):
    """Hash the working tree including untracked source; detect tool/context changes.

    Return None on unreadable or ambiguous inputs, forcing full verification.
    Runtime dependencies are still independently validated by release_gate.
    """
    root = Path(root).resolve()
    env = os.environ if environment is None else environment
    try:
        proc = subprocess.run(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'],
                              cwd=root, capture_output=True, check=True)
        files = {}
        for name in sorted(set(proc.stdout.decode('utf-8').split('\0')) - {''}):
            path = root / name
            if path.is_symlink() or (path.exists() and not path.is_file()):
                return None
            if path.is_file():
                files[name] = file_digest(path)
            # An absent tracked path is represented by its absence, not a
            # reusable hash; removal is detected by the union comparison.
        for name in ('third_party/imgui/manifest.json', 'third_party/dxc/manifest.json'):
            path = root / name
            if path.is_file():
                files[name] = file_digest(path)
        tools = {}
        for name in ('zig', 'cl', 'clang-cl', 'clang-tidy', 'clang-format', 'glslangValidator', 'spirv-cross'):
            tool = shutil.which(name, path=env.get('PATH', ''))
            if tool:
                tools[name] = (str(Path(tool).resolve()), file_digest(tool))
            else:
                tools[name] = None
        for name in ('SHADERWALL_FXC', 'SHADERWALL_DXC', 'SHADERWALL_GLSLANG', 'SHADERWALL_SPIRV_CROSS', 'SHADERWALL_COMPILE'):
            if env.get(name):
                path = Path(env[name])
                if not path.is_file():
                    return None
                tools[name] = (str(path.resolve()), file_digest(path))
        context = digest([sorted(env.items()), sys.version, platform.platform(), tools])
        return {'schema': 1, 'context': context, 'files': files}
    except (OSError, ValueError, subprocess.SubprocessError, UnicodeError):
        return None


def plan(root, previous, current):
    if not isinstance(previous, dict) or not isinstance(current, dict):
        return Plan(True, reason='No complete verified source baseline')
    if previous.get('schema') != 1 or current.get('schema') != 1 or previous.get('context') != current.get('context'):
        return Plan(True, reason='Verification or toolchain context changed')
    old, new = previous.get('files'), current.get('files')
    if not isinstance(old, dict) or not isinstance(new, dict):
        return Plan(True, reason='Invalid source baseline')
    changed = sorted(k for k in old.keys() | new.keys() if old.get(k) != new.get(k))
    if not changed:
        return Plan(False, ('smoke',), reason='Unchanged verified source; run CPU smoke, not a cached test pass')
    native_changes = set()
    for path in changed:
        p = PurePosixPath(path)
        if path in new and p.parent == PurePosixPath('shaders') and p.suffix.lower() in NATIVE_SUFFIXES:
            try:
                native_changes.add(resolve_shader(root, path))
            except (OSError, ValueError, KeyError, TypeError):
                pass  # full catalogue and functional gates must diagnose this
    def full(reason):
        return Plan(True, shaders=tuple(sorted(native_changes)), reason=reason)
    if any(k not in old or k not in new for k in changed):
        return full('Source addition, removal or rename requires full verification')
    # The Zig product graph is not yet compiler-depfile-indexed. A test-source
    # change can be mapped to its existing validator groups; any production
    # C++/header or unknown dependency falls back to full, including shared
    # renderer changes and conditional compile configurations.
    groups, shaders = set(), set()
    for path in changed:
        p = PurePosixPath(path)
        if p.parent == PurePosixPath('tests') and p.suffix == '.cpp':
            owners = {g for g, targets in GROUP_TARGETS.items() if g != 'smoke' and p.stem in targets}
            if not owners:
                return full('Unmapped test source: ' + path)
            groups |= owners
        elif p.parent == PurePosixPath('shaders') and p.suffix.lower() in NATIVE_SUFFIXES:
            try:
                entries, defaults = catalogue(root)
                matched = [row for row in entries if row.get('file') == p.name]
                if len(matched) != 1:
                    return full('Unmapped shader payload: ' + path)
                shaders.add(resolve_shader(root, p.name))
                # Existing validators inspect the catalogue, defaults, authored
                # metadata, shader output and actual editor previews. Keep them
                # until finer per-case selection is proven. Native graph changes
                # also run graph and aggregate timing regressions.
                groups |= {'shader', 'settings', 'hdr', 'editor', 'python'}
                if p.suffix.lower() == '.swg':
                    groups |= {'graph', 'performance'}
                if matched[0]['id'] in defaults.values():
                    groups |= {'multi', 'saver'}
            except (OSError, ValueError, KeyError, TypeError):
                return full('Uncertain shader catalogue dependency: ' + path)
        else:
            return full('Unknown or shared dependency: ' + path)
    return Plan(False, ordered_groups(groups), tuple(sorted(shaders)), 'Affected components: ' + ', '.join(changed))
