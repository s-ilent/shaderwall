"""Shadow reverse dependency index from *actual compiler-emitted* depfiles.

The collector must provide an authoritative expected target/config/TU roster.
One target can have multiple configurations; do not merge their compile commands.
This reader deliberately does not infer roster completeness from available .d files.
It is a qualification tool, not a verification gate or cache of test results.
"""
import argparse
import json
from pathlib import Path
import sys


def read_depfile(path):
    """Single-target make depfile (no -MP), with escaped spaces and continuations.

    Use an explicit `-MT swverify` when recording the depfile to avoid ambiguity
    over Windows drive letters in the make target. Reject unsupported syntax.
    """
    text = Path(path).read_text(encoding='utf-8').replace('\\\n', '')
    if not text.startswith('swverify:') or '\n' in text.strip():
        raise ValueError('Expected single-target -MT swverify dependency file')
    words, word, i = [], [], len('swverify:')
    while i < len(text):
        c = text[i]
        if c == '\\':
            if i + 1 == len(text) or text[i+1] not in (' ', '\t', '#', '\\', ':'):
                raise ValueError('Unsupported make escape; emit forward-slash paths')
            word.append(text[i+1]); i += 2; continue
        if c == '$':
            if i + 1 == len(text) or text[i+1] != '$':
                raise ValueError('Unsupported make variable')
            word.append('$'); i += 2; continue
        if c.isspace():
            if word: words.append(''.join(word)); word=[]
        elif c == '#':
            raise ValueError('Unexpected comment in depfile')
        else: word.append(c)
        i += 1
    if word: words.append(''.join(word))
    if not words: raise ValueError('Empty dependency trace')
    return words


def index(root, expected, traces):
    """Return reverse repo-local dependency map, or fail on incomplete traces.

    `expected`: [{target, configuration, source}], one row per actual TU.
    `traces`: same identity fields plus cwd and depfile. A config is an opaque
    identifier for the full real compiler argv/environment/toolchain identity.
    """
    root = Path(root).resolve()
    def key(row):
        result = tuple(row[k] for k in ('target', 'configuration', 'source'))
        if not all(isinstance(s, str) and s for s in result):
            raise ValueError('Invalid target/configuration/source identity')
        return result
    wanted = {key(row) for row in expected}
    seen = {key(row) for row in traces}
    if not wanted or len(wanted) != len(expected) or len(seen) != len(traces) or seen != wanted:
        raise ValueError('Incomplete or duplicate compilation roster')
    reverse = {}
    for row in traces:
        target, config, source = key(row)
        source_path = (root / source).resolve()
        if root not in source_path.parents or not source_path.is_file():
            raise ValueError('Invalid source: '+source)
        cwd = Path(row['cwd']).resolve()
        found = set()
        for word in read_depfile(row['depfile']):
            path = (cwd / word).resolve()
            if not path.is_file(): raise ValueError('Missing traced input: '+word)
            if root in path.parents:
                found.add(path.relative_to(root).as_posix())
        if source_path.relative_to(root).as_posix() not in found:
            raise ValueError('Trace does not include its translation unit: '+source)
        for path in found:
            reverse.setdefault(path, set()).add(target)
    return {path: sorted(targets) for path, targets in sorted(reverse.items())}


def affected(reverse, changed):
    unknown = sorted(set(changed) - reverse.keys())
    return {'mode': 'shadow-only', 'unmapped': unknown,
            'targets': sorted({t for p in changed for t in reverse.get(p, [])}),
            'requires_full': bool(unknown)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--roster', required=True, type=Path)
    parser.add_argument('--traces', required=True, type=Path)
    parser.add_argument('--changed', nargs='*', default=[])
    args = parser.parse_args()
    try:
        expected=json.loads(args.roster.read_text(encoding='utf-8'))
        traces=json.loads(args.traces.read_text(encoding='utf-8'))
        reverse=index(args.root,expected,traces)
        print(json.dumps({'reverse':reverse,'impact':affected(reverse,args.changed)},indent=2))
        return 0
    except (OSError, ValueError, TypeError, KeyError) as exc:
        print('Dependency graph:',exc,file=sys.stderr);return 1


if __name__=='__main__':sys.exit(main())
