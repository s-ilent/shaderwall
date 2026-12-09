"""Observe real incremental Zig outputs, without using them to skip tests yet.

A full successful gate may publish the comparison baseline. Hashing binaries
rather than guessing #include relationships exposes actual linked consumers,
including all conditional compiler flags. Binary equality does not alone prove
source-level/runtime fixture dependency equality; this is shadow-mode evidence.
"""
import json
from pathlib import Path
from verify_source_mirror import hash_file


def inventory(build):
    root = Path(build) / 'build'
    outputs = {}
    for sub in ('bin', 'validation'):
        folder = root / sub
        if not folder.is_dir():
            raise ValueError('Missing complete build output: ' + sub)
        for file in sorted(folder.iterdir()):
            if file.suffix.lower() in ('.exe', '.scr', '.dll'):
                if file.is_symlink() or not file.is_file():
                    raise ValueError('Invalid native output: ' + str(file))
                outputs[file.relative_to(root).as_posix()] = hash_file(file)
    if not outputs:
        raise ValueError('No native outputs')
    return outputs


def read_baseline(path):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return None


def observation(previous, current, targets):
    result = {'schema': 1, 'mode': 'shadow-only', 'candidate_groups': [], 'full_required': True,
              'changed_outputs': [], 'changed_inputs': [], 'unmapped_outputs': []}
    def finish(reason):
        result['reason'] = reason
        return result
    if not isinstance(previous, dict) or previous.get('schema') != 1:
        return finish('No successful full-build baseline')
    if previous.get('context') != current.get('context'):
        return finish('Build context changed')
    old, new = previous.get('outputs'), current.get('outputs')
    oldsrc, newsrc = previous.get('inputs'), current.get('inputs')
    if not all(isinstance(x, dict) for x in (old, new, oldsrc, newsrc)):
        return finish('Incomplete build inventory')
    if old.keys() != new.keys() or oldsrc.keys() != newsrc.keys():
        return finish('Build input or output inventory changed')
    changed = sorted(p for p in new if old[p] != new[p])
    inputs = sorted(p for p in newsrc if oldsrc[p] != newsrc[p])
    result['changed_outputs'] = changed
    result['changed_inputs'] = inputs
    if any(not (p.startswith(('src/', 'tests/')) and Path(p).suffix in ('.cpp', '.h', '.hpp', '.inl', '.inc')) for p in inputs):
        return finish('Non-C++ inputs changed')
    groups = {'python', 'smoke'}  # source-reading tests still need execution
    for output in changed:
        path = Path(output)
        if path.suffix.lower() == '.dll':
            result['unmapped_outputs'].append(output)
            continue
        name = 'saver-integration' if path.name == 'saver-test.scr' else path.stem
        owners = {g for g, names in targets.items() if g != 'smoke' and name in names}
        if not owners:
            result['unmapped_outputs'].append(output)
        groups |= owners
    if result['unmapped_outputs']:
        return finish('One or more changed native outputs have no audited validator mapping')
    if any(p in inputs for p in ('src/renderer.h', 'src/d3d12_single.h', 'src/render_graph.h', 'src/shader_source.h')):
        return finish('Shared renderer/loader change')
    if 'performance' in groups:
        groups.add('graph')
    result['candidate_groups'] = sorted(groups)
    # Even when a candidate exists, the actual full gate runs until dependency
    # and fixture coverage are qualified on Windows. No pass is inferred here.
    return finish('Candidate for native equivalence testing; full gate remains authoritative')
