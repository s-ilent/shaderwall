#!/usr/bin/env python3
"""Generate the final deployment-name/preflight diff; no checkout edits."""
import argparse
import difflib
from pathlib import Path
import sys
import re


def once(s, old, new):
    if s.count(old) != 1:
        raise ValueError(f'expected one anchor: {old!r}')
    return s.replace(old, new, 1)


def main_source(s):
    s = once(s, '#include "d3d12_single.h"', '#include "d3d12_single.h"\n#include "d3d12_backend_check.h"')
    return once(s, '        if (swmulti_win::requested(argc, argv))', '''#ifdef SW_D3D12_EXPERIMENT
        if (argc == 2 && std::wstring(argv[1]) == L"--backend-check") return sw12::backend_check();
#endif
        if (swmulti_win::requested(argc, argv))''')


def editor(s):
    s = once(s, '#include "embedded_preview.h"', '#include "embedded_preview.h"\n#include "deployment_win.h"')
    # Keep existing experimental filenames for development binaries, but use canonical
    # sibling paths when the selected set is packaged under production filenames.
    for name, canonical in [('native_engine_name', 'ShaderWall.exe'), ('experimental_saver_name', 'ShaderWall.scr')]:
        # Uses, not definitions. All currently compiled branches define the constants.
        pattern = r'\bdir\s*/\s*' + name + r'\b'
        s, count = re.subn(pattern, f'dir / swdeploy::sibling(L"ShaderWallSettings.exe", L"{canonical}", {name})', s)
        if count != (2 if name == 'native_engine_name' else 1):
            raise ValueError(f'unexpected number of {name} call sites: {count}')
    return s


def saver(s):
    s = once(s, '#include "renderer.h"', '#include "renderer.h"\n#include "deployment_win.h"')
    # Only canonical saver deployment must not fall back to an experimental editor.
    anchor = '        if (!fs::is_regular_file(editor)) editor = shader_source::executable_dir() / L"ShaderWallSettingsD3D12.exe";'
    s = once(s, anchor, '''        if (swdeploy::same_filename(swdeploy::module_filename(), L"ShaderWall.scr"))
            editor = shader_source::executable_dir() / L"ShaderWallSettings.exe";
        else if (!fs::is_regular_file(editor)) editor = shader_source::executable_dir() / L"ShaderWallSettingsD3D12.exe";''')
    return s


def build(s):
    return once(s, '    if (d3d12_probe) {', '''    if (d3d12_probe) {
        testProgram(b, target, optimize, .{
            .name = "deployment_names_test",
            .out_name = "deployment_names_test.exe",
            .sources = &.{"tests/deployment_names_test.cpp"},
        });''')


def generate(root):
    patches = []
    for path, edit in [('src/main.cpp', main_source), ('src/settings_editor.cpp', editor), ('src/saver.cpp', saver), ('build.zig', build)]:
        before = (root / path).read_text(encoding='utf-8')
        after = edit(before)
        patches.append(f'diff --git a/{path} b/{path}\n' + ''.join(difflib.unified_diff(before.splitlines(True), after.splitlines(True), 'a/' + path, 'b/' + path)))
    return ''.join(patches)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--repo', type=Path, default=Path.cwd())
    a = p.parse_args()
    try:
        patch = generate(a.repo)
    except (OSError, ValueError) as e:
        print(f'Deployment integration refused: {e}', file=sys.stderr)
        return 1
    sys.stdout.buffer.write(patch.encode('utf-8'))
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
