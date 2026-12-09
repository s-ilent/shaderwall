"""All-or-none validation of the pinned DXC files in a staged distribution."""
import hashlib
import json

import fetch_dxc

DXC_MANIFEST = 'dxc-manifest.json'
DXC_PAYLOADS = {'dxcompiler.dll': 'bin/x64/dxcompiler.dll',
                'dxil.dll': 'bin/x64/dxil.dll',
                'DXC-NOTICES.txt': 'DXC-NOTICES.txt'}
DXC_FILES = frozenset(DXC_PAYLOADS) | {DXC_MANIFEST}


def check_dxc_bundle(files):
    """Return required names, accepting historical D3D11-only packages.

    A provisioning manifest is an integrity record, not proof of archive
    provenance. Release qualification also compares to the provisioned build.
    """
    present = DXC_FILES.intersection(files)
    if not present:
        return set()
    if present != DXC_FILES:
        raise ValueError('Incomplete DXC distribution: '+', '.join(sorted(DXC_FILES-present)))
    try:
        manifest = json.loads(files[DXC_MANIFEST])
        if manifest['tag'] != fetch_dxc.TAG or manifest['archive_sha256'] != fetch_dxc.SHA:
            raise ValueError('Unexpected DXC distribution identity')
        for name, original in DXC_PAYLOADS.items():
            if hashlib.sha256(files[name]).hexdigest() != manifest['files'][original]:
                raise ValueError('DXC distribution hash mismatch: '+name)
    except (KeyError, TypeError, UnicodeError) as exc:
        raise ValueError('Invalid DXC distribution manifest') from exc
    return set(DXC_FILES)
